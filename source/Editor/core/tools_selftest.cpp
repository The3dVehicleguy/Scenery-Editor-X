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
 * tools_selftest.cpp
 * -------------------------------------------------------
 * Created: 19/10/2026
 * -------------------------------------------------------
 */
#include "tools_selftest.h"
#include "airport_edit.h"
#include "asset_thumbnails.h"
#include "editor_airports.h"
#include "editor_camera.h"
#include "edit_changes.h"
#include "editor_context.h"
#include "editor_history.h"
#include "editor_project.h"
#include "editor_scene.h"
#include "editor_selection.h"
#include "editor_terrain.h"
#include "editor_tools.h"
#include "editor_traffic.h"
#include "editor_ui.h"
#include "editor_visibility.h"
#include "facade_authoring.h"
#include "facade_tool.h"
#include "node_tool.h"
#include "selection_bounds.h"
#include "sign_placement.h"
#include "traffic_models.h"
#include "traffic_overlay.h"
#include "traffic_player.h"
#include "transform_tool.h"
#include "viewport_gizmo.h"
#include "viewport_menus.h"
#include <Editor/panels/sign_editor_panel.h>
#include <Editor/panels/sign_preview.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <unordered_set>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/renderer/font/font_awesome.h>
#include <SceneryEditorX/renderer/gbuffer.h>
#include <SceneryEditorX/renderer/renderer.h>
#include <SceneryEditorX/renderer/gpu_scene.h>
#include <SceneryEditorX/renderer/scene_picking.h>
#include <SceneryEditorX/renderer/ui/ui_impl.h>
#include <SceneryEditorX/renderer/ui/source/imgui/imgui_internal.h>
#include <SceneryEditorX/scene/components/renderable.h>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/xplane/xp_facade_writer.h>
#include <SceneryEditorX/xplane/xp_library_manager.h>
#include <SceneryEditorX/xplane/xp_texture_loader.h>
#include <SceneryEditorX/xplane/xp_scene.h>
#include <SceneryEditorX/xplane/xp_sign_kit.h>
#include <SceneryEditorX/xplane/xp_terrain_scene.h>

// -------------------------------------------------------

namespace SceneryEditorX::ToolsSelfTest
{
	using EditorSelection::Target;
	using XPlane::AirportElementKind;

	namespace
	{
		constexpr const char *LOG_TAG = "SelfTest";
		constexpr const char *FRAMING_MODAL = "Frame Selection self-test###SelfTestFramingModal";

		enum class Step : uint8_t
		{
			WaitScene,
			Pick,
			WaitPick,
			Visibility,
			OutlinerIds,
			ToolbarIds,
			OrthoTop,
			OrthoPick,
			OrthoWaitPick,
			DatarefOverrides,
			FlyNavigation,
			Framing,
			LibraryFilters,
			LargePolygonCreate,
			LargePolygonSelect,
			LargePolygonEdit,
			LargePolygonCheck,
			Thumbnails,
			ThumbnailsWait,
			ExtraView,
			ExtraViewResize,
			ExtraViewCheck,
			ItemMove,
			ItemUndo,
			ItemRedo,
			ItemRotate,
			ItemRotateUndo,
			ObjectMove,
			ObjectUndo,
			RowMove,
			RowUndo,
			GizmoBegin,
			GizmoObjectSelect,
			GizmoObjectMove,
			GizmoObjectMoveCheck,
			GizmoObjectCancel,
			GizmoObjectCancelCheck,
			GizmoObjectRotate,
			GizmoObjectRotateCheck,
			GizmoShapeSelect,
			GizmoShapeScale,
			GizmoShapeScaleCheck,
			GizmoNodesSelect,
			GizmoNodesPick,
			GizmoNodesMove,
			GizmoNodesMoveCheck,
			GizmoNodesRotate,
			GizmoNodesRotateCheck,
			GizmoEnd,
			GizmoDrag,
			NodeSelect,
			NodeMove,
			NodeUndo,
			NodeTypes,
			NodeTypesCheck,
			BSpline,
			BSplineMove,
			BSplineCheck,
			BSplineUndoCheck,
			LineClose,
			LineCloseUndo,
			RoadsCreate,
			RoadsDrawn,
			RoadsJunction,
			RoadsJunctionUndo,
			RoadsEnd,
			RoadsEndUndo,
			FacadesCreate,
			FacadesDrawn,
			FacadesEdit,
			FacadeShowcase,
			FacadeShowcaseMenu,
			FacadeShowcaseHold,
			FacadeHotboxHold,
			AuthorBuilding,
			AuthorBuildingDrawn,
			AuthorBuildingLive,
			AuthorCurb,
			AuthorCurbDrawn,
			AuthorType2Copy,
			AuthorType2Drawn,
			FacadesUndo,
			Delete,
			DeleteUndo,
			Box,
			WaitBox,
			SignBegin,
			SignAdd,
			SignSelected,
			SignUndoRedo,
			SignSky,
			SignSkyCheck,
			SignGround,
			SignGroundCheck,
			SignGroundSelected,
			SignEscape,
			SignUpdate,
			SignUpdateCheck,
			SignSource,
			SignLocks,
			SignKit,
			SignEnd,
			SignClick,
			Traffic,
			Finish,
			Showcase,
			ShowcaseSpline,
			ShowcaseNodes,
			ShowcaseHold,
			ShowcaseUndo,
			GizmoShowcase,
			GizmoShowcaseHold,
			Cleanup,
			Reselect,
			Done
		};

		/* @brief One Frame Selection check: what is selected, and how it is framed. */
		struct FrameCase
		{
			std::string what;
			Target target;
			bool node = false;		// Its first node picked with the node tool: just the node is framed
			bool key = false;		// Framed by pressing F (scripted) with the OUTLINER focused
			bool modal = false;		// F pressed (scripted) while an ImGui modal is open: the camera stays put
			std::vector<Target> others;	// Selected with it (framed together)
		};

		struct State
		{
			bool enabled = false;
			Step step = Step::WaitScene;
			int wait = 0;
			int frames = 0;
			int stableFrames = 0;
			uint64_t structure = 0;
			uint64_t ticket = 0;
			int pickAttempts = 0;
			std::optional<ViewportCamera::Rig> rigBefore;
			std::string largeItem;					// A ~3000 node polygon (editing big shapes stays smooth)
			int largeEdits = 0;
			float largeWorstFrame = 0.0f;			// Seconds, the slowest frame while editing it
			uint32_t largeVerticesBefore = 0;		// Global geometry buffer size before the edits
			std::vector<std::filesystem::path> thumbnailFiles;	// One library asset of each kind with a thumbnail
			int thumbnailFrames = 0;
			uint32_t extraView = 0;					// A second renderer view (VIEWPORT 2's kind), made and resized here
			uint32_t extraViewsBefore = 0;
			int extraViewFrames = 0;
			uint32_t largeVerticesAfterAdd = 0;	// The view before the orthographic steps (put back after)

			// Per-object datarefs (issue 75): an animated placement given its own value, and a twin of it that isn't
			int datarefPhase = 0;
			uint64_t datarefObject = 0;
			uint64_t datarefTwin = 0;
			uint64_t datarefGroup = 0;			// Holds the twin (a root with a parent stays out of the project)
			uint32_t datarefIndex = 0;			// Into the object's Obj8Data::datarefs
			std::optional<XPlane::DatarefControl> datarefShared;	// The shared control before (put back after)
			float datarefOwn = 0.0f;
			float datarefSharedValue = 0.0f;
			int datarefWaitFrames = 0;			// Waiting for the twin to load

			// FLY navigation (issue 79): scripted keys and Alt + left drags, with the camera's input unlocked for them
			int flyPhase = 0;
			int flyFrames = 0;
			bool flyWasLocked = false;
			std::optional<ViewportCamera::Rig> flyRig;	// The view before (put back after)
			ViewportCamera::Rig flyFrom;				// The rig a gesture started from

			// Frame Selection (F): each kind of target framed in turn from the same start view, the last one by the F key
			// pressed while another panel has the keyboard
			std::vector<FrameCase> frameCases;
			bool framePrepared = false;
			size_t frameCase = 0;
			int framePhase = 0;
			int frameFrames = 0;
			bool frameWasLocked = false;
			std::optional<ViewportCamera::Rig> frameRig;	// The start view (put back after)
			ViewFraming::Box frameBox;						// What the case's framing fits
			double frameMeasureMs = 0.0;					// What working the box out took
			std::optional<ViewportCamera::Rig> frameBefore;	// The modal case: the view before F was pressed
			bool frameModalOpen = false;					// The modal case's modal is up (drawn every frame of it)
			bool frameModalClose = false;					// ...and closes on its next frame
			ViewFraming::Box frameShapeBox;					// The node case: the whole shape, for comparison

			int passed = 0;
			int failed = 0;

			std::optional<Target> picked;		// The object covering most of the picked image, selected at the end
			std::string itemId;					// A project polygon
			std::optional<ProjectFile::SceneryItem> itemBefore, itemAfter;
			std::string objectId;				// A project .obj item
			std::optional<ProjectFile::SceneryItem> objectBefore;
			uint32_t pavement = ~0u;			// An airport pavement row
			AirportEdit::Snapshot rowBefore;
			std::string lineId;					// A project line (.lin) or string
			std::optional<ProjectFile::SceneryItem> lineBefore;

			std::vector<std::string> roadItems;	// Road nodes West, Middle, East, then the roads West-Middle, Middle-East
			std::vector<ProjectFile::SceneryItem> roadsBefore;
			bool roadMoved = false;	// The junction drag made an undo step (undone next)

			std::vector<std::string> facadeItems;	// The curved sidewalk, the skewed outline, the hangar door line, then what the edits added
			size_t itemsBefore = 0;					// Project items before the facade tests
			int facadeEdits = 0;					// Undo steps the facade tests pushed
			double doorLength = 0.0;				// The door facade's first natural length
			bool facadeShowcase = false;			// --facade-showcase
			std::vector<std::filesystem::path> authoredFiles;	// Files the authoring steps wrote (removed at the end)
			std::filesystem::path authoredFolder;	// The project's facades folder when the test created it
			float authoredScale = 0.0f;				// The building's SCALE after the live edit
			bool hadRecovery = false;			// The project had unsaved work from an earlier session when the test started
			bool showcase = false;				// --tools-selftest-showcase
			std::optional<Target> showcaseOther;	// The bezier shape shown beside the B-spline pavement
			std::vector<std::pair<Target, AirportEdit::Snapshot>> showcaseRows;
			int showcaseEdits = 0;				// Undo steps the showcase pushed
			int holdFrames = 0;

			// Gizmo checks: scripted mouse drags on the gizmo's handles
			bool gizmoOnly = false;				// --gizmo-selftest / --gizmo-showcase: just these
			bool gizmoShowcase = false;			// --gizmo-showcase: then each gizmo held for screenshots
			bool snapBefore = false;
			bool localBefore = false;
			std::optional<ViewportCamera::Rig> gizmoRig;	// The view before (the checks frame what they drag)
			std::string gizmoObject;			// A placed .obj project item
			std::string gizmoShape;				// A project polygon
			std::optional<ProjectFile::SceneryItem> gizmoBefore;
			uint32_t gizmoPavement = ~0u;		// An airport pavement, for the node gizmo
			AirportEdit::Snapshot gizmoRow;
			double expected = 0.0;				// What the drag should do: meters, degrees or a factor
			ViewportGizmo::Handle dragHandle = ViewportGizmo::HandleNone;
			ImVec2 dragFrom, dragMid, dragTo;
			bool dragCancel = false;			// Esc halfway through
			bool dragRetried = false;			// The hover was checked again once
			int dragPhase = 0;
			bool dragHold = false;				// Showcase: stays pressed at the midpoint until the hold ends
			Step dragNext = Step::Done;
			uint64_t historyBefore = 0;
			int showcaseStage = 0;
			// Hide, lock and isolate (issue 104): the most covered selectable target, each checked against a new pick
			std::optional<Target> visTarget;
			int visPhase = 0;
			int visFrames = 0;
			uint64_t visTicket = 0;
			// OUTLINER IDs (issues 114, 115): the scripted mouse down the eye, lock and name columns, ImGui's ID check after each point
			int idPhase = 0;
			ImGuiID idFocused = 0;					// The window that had the keyboard before (focused again after)
			ImGuiID idWindow = 0;					// The OUTLINER's row list (a child window)
			std::vector<std::pair<ImVec2, int>> idPoints;	// Where the mouse goes, and the column: 0 eye, 1 lock, 2 name
			size_t idPoint = 0;
			int idHovered[3] = {};					// Points per column that hovered an item of the list
			int idConflicts = 0;
			// Viewport toolbar IDs (issue 150): local gizmo axes and perspective both show the cube icon, the scripted mouse
			// along the strip, ImGui's ID check after each point
			int tbPhase = 0;
			ImGuiID tbWindow = 0;					// The viewport's toolbar (a child window)
			std::vector<ImVec2> tbPoints;
			size_t tbPoint = 0;
			int tbHovered = 0;						// Points that hovered an item of the toolbar
			int tbConflicts = 0;
			bool tbLocalBefore = false;
			bool tbOrthoBefore = false;

			// SIGN EDITOR into the scene (issue 116, SignPlacement): --sign-selftest
			bool signOnly = false;
			std::optional<ViewportCamera::Rig> signRig;	// The view before (put back after)
			bool signTilted = false;				// The camera was turned up to see the sky
			size_t signsBefore = 0;					// The airport's signs before the checks
			size_t signsAtClick = 0;				// ... and before a scripted click
			uint32_t signIndex = 0;					// The sign AddSign added
			XPlane::AptSign signAdded;				// ... as it was added
			Point3 signHit;							// Where the view's ray met the ground
			int signFrames = 0;
			int signPhase = 0;
			ImVec2 signClick;						// Where a scripted placement click goes
			Step signNext = Step::Done;				// ... and what comes after it
			uint64_t signSelection = 0;				// EditorSelection's revision before a click
			uint64_t signHistory = 0;				// EditorHistory's revision before a step
			uint64_t signEntity = 0;				// The sign's entity before an update
			AirportEdit::Snapshot signRow;			// The sign before an update
			std::optional<SignPlacement::SignSource> signSource;	// An airport sign kept as the SIGN EDITOR keeps one
			XPlane::AptSign signLower;				// The sign deleted below it (compared after its undo)
			size_t signsAtSource = 0;				// The airport's signs before those deletes

			// Signs drawn with a sign kit (issue 116 part 4), after the SIGN EDITOR's checks
			int kitPhase = 0;
			int kitFrames = 0;
			std::filesystem::path kitFolder;		// A made-up kit written for the checks (removed afterwards)
			std::optional<XPlane::SceneAirports::SignKitSet> kitBefore;	// The scene's kits before (put back after)
			std::shared_ptr<const XPlane::SignKit> kit;	// The kit the checks draw with
			std::string kitId;
			uint32_t kitOther = ~0u;				// Another sign drawn with the kit (left alone by an edit of ours)
			std::vector<uint64_t> kitObjects;		// Our sign's objects (merged sign, then supports) before a step
			std::vector<uint64_t> kitOtherObjects;	// ... and the other sign's
			AirportEdit::Snapshot kitRow;			// Our sign before it is moved
			size_t kitSignsBefore = 0;				// The airport's signs before the sign the kit can't show
			std::string kitUnshowable;				// Sign text the kit can't show
			uint64_t kitHistory = 0;				// EditorHistory's revision before a PROPERTIES edit

			// Airport traffic (issue 145): --traffic-selftest
			bool trafficOnly = false;
			std::optional<ViewportCamera::Rig> trafficView;	// Above the aircraft that is clicked
			int trafficPhase = 0;
			int trafficFrames = 0;
			std::optional<ViewportCamera::Rig> trafficRig;	// The view before (put back after)
			XPlane::TrafficScenario trafficScenario;		// The panel's before (put back after)
			TrafficPlayer::Options trafficOptions;
			double trafficSpeed = 1.0;
			size_t trafficItems = 0;				// Project items before
			uint64_t trafficRun = 0;				// The run's fingerprint at the time that is jumped back to
			uint32_t trafficAircraft = 0;			// The one that is clicked
			double trafficSeconds = 0.0;			// Where the run was at the last look
			uint64_t trafficAirport = 0;			// EditorTraffic's airport revision before an edit
			AirportEdit::Snapshot trafficRow;		// The ramp start before it is moved
			float trafficHeading = 0.0f;			// Its heading with more digits than PROPERTIES shows
			EditorTraffic::Overlays trafficOverlays;		// The panel's before (put back after)
			std::string trafficPicked;				// The airline picked before (put back after)
			std::vector<XPlane::AirlineTraffic> trafficAirlines;
			std::string trafficAirline;				// The one that is looked at
			uint32_t trafficRamp = 0;				// Its ramp start that is edited
			size_t trafficProblems = 0;				// What the checks found before
			size_t trafficRampStarts = 0;			// How many there were before one is deleted
		};

		State &S()
		{
			static State state;
			return state;
		}

		void Check(const bool ok, const std::string &what)
		{
			State &s = S();
			if (ok)
			{
				++s.passed;
				EDITOR_INFO_TAG(LOG_TAG, "PASS {}", what);
			}
			else
			{
				++s.failed;
				EDITOR_ERROR_TAG(LOG_TAG, "FAIL {}", what);
			}
		}

		ProjectFile::SceneryItem *FindItem(const std::string &id)
		{
			ProjectFile::ProjectDocument *document = EditorProjects::GetDocument();
			return document && !id.empty() ? document->FindItem(id) : nullptr;
		}

		bool SameItem(const ProjectFile::SceneryItem &a, const ProjectFile::SceneryItem &b)
		{
			return a.id == b.id && a.kind == b.kind && a.name == b.name && a.resource == b.resource && a.latitude == b.latitude && a.longitude == b.longitude &&
				a.altitude == b.altitude && a.heading == b.heading && a.rings == b.rings && a.textureHeading == b.textureHeading && a.closed == b.closed;
		}

		bool SameChains(const std::vector<XPlane::AptNodeChain> &a, const std::vector<XPlane::AptNodeChain> &b)
		{
			if (a.size() != b.size())
				return false;
			for (size_t c = 0; c < a.size(); ++c)
			{
				if (a[c].closed != b[c].closed || a[c].nodes.size() != b[c].nodes.size())
					return false;
				for (size_t n = 0; n < a[c].nodes.size(); ++n)
				{
					const XPlane::AptNode &x = a[c].nodes[n];
					const XPlane::AptNode &y = b[c].nodes[n];
					if (x.latitude != y.latitude || x.longitude != y.longitude || x.hasControl != y.hasControl || x.lineType != y.lineType || x.lightType != y.lightType ||
						(x.hasControl && (x.controlLatitude != y.controlLatitude || x.controlLongitude != y.controlLongitude)))
						return false;
				}
			}
			return true;
		}

		const std::vector<XPlane::AptNodeChain> *PavementRings(const AirportEdit::Snapshot &snapshot)
		{
			const XPlane::AptPavement *pavement = std::get_if<XPlane::AptPavement>(&snapshot);
			return pavement ? &pavement->rings : nullptr;
		}

		/* @brief The node chains a pavement or painted line row copy holds. */
		const std::vector<XPlane::AptNodeChain> *ShapeChains(const AirportEdit::Snapshot &snapshot)
		{
			if (const XPlane::AptLinearFeature *line = std::get_if<XPlane::AptLinearFeature>(&snapshot))
				return &line->chains;
			return PavementRings(snapshot);
		}

		/* @brief Screen rectangle an entity's drawn box covers (false when part of it is behind the camera). */
		bool ScreenBounds(const ViewportView &view, const entt::entity handle, ImVec2 &min, ImVec2 &max)
		{
			Entity *entity = EditorScene::FindEntity(handle);
			Renderable *renderable = entity ? entity->GetComponent<Renderable>() : nullptr;
			if (!renderable)
				return false;
			const xMath::BoundingBox &box = renderable->GetBoundingBoxMesh();
			const xMath::Matrix world = entity->GetMatrix();
			const Vec3 lo = box.GetMin(), hi = box.GetMax();
			min = ImVec2(1e9f, 1e9f);
			max = ImVec2(-1e9f, -1e9f);
			for (int corner = 0; corner < 8; ++corner)
			{
				const double x = (corner & 1) ? hi.x : lo.x, y = (corner & 2) ? hi.y : lo.y, z = (corner & 4) ? hi.z : lo.z;
				const Point3 p{ x * world.m00 + y * world.m10 + z * world.m20 + world.m30, x * world.m01 + y * world.m11 + z * world.m21 + world.m31, x * world.m02 + y * world.m12 + z * world.m22 + world.m32 };
				ImVec2 screen;
				if (!view.WorldToScreen(p, screen))
					return false;
				min = ImVec2(std::min(min.x, screen.x), std::min(min.y, screen.y));
				max = ImVec2(std::max(max.x, screen.x), std::max(max.y, screen.y));
			}
			return true;
		}

		/* @brief The pick ids line up with what is drawn: sampled pixels fall inside the projected boxes of the entities they name. */
		void CheckPicks(const ViewportView &view, const ScenePicking::Result &result, const float renderWidth, const float renderHeight, const bool remember = true)
		{
			State &s = S();
			entt::registry *registry = EditorScene::GetRegistry();
			if (!registry || result.ids.empty())
			{
				Check(false, "pick readback returned the region");
				return;
			}

			std::map<uint32_t, size_t> pixels;
			size_t covered = 0;
			for (const uint32_t id : result.ids)
			{
				if (id != 0)
				{
					++pixels[id];
					++covered;
				}
			}
			const GpuScene::Stats &gpu = GpuScene::GetStats();
			EDITOR_INFO_TAG(LOG_TAG, "Pick readback: {} x {} pixels, {} drawn ({} distinct entities); GPU scene {} instances, {} visible ({} late, {} occluded)",
				result.width, result.height, covered, pixels.size(), gpu.instances, gpu.visibleInstances, gpu.lateInstances, gpu.occludedInstances);
			Check(covered > 0, "pick ids cover the drawn scene");

			// Sample a grid; each sampled id's entity box (projected) must contain the pixel
			size_t checked = 0, inside = 0;
			for (int gy = 1; gy <= 9; ++gy)
			{
				for (int gx = 1; gx <= 13; ++gx)
				{
					const uint32_t px = result.width * gx / 14, py = result.height * gy / 10;
					const uint32_t id = result.ids[static_cast<size_t>(py) * result.width + px];
					if (id == 0)
						continue;
					const entt::entity handle = ScenePicking::Resolve(*registry, id);
					ImVec2 min, max;
					if (handle == entt::null || !ScreenBounds(view, handle, min, max))
						continue;
					const ImVec2 screen(view.imageMin.x + (static_cast<float>(result.x + px) + 0.5f) * view.imageSize.x / renderWidth,
						view.imageMin.y + (static_cast<float>(result.y + py) + 0.5f) * view.imageSize.y / renderHeight);
					++checked;
					constexpr float slack = 3.0f;
					if (screen.x >= min.x - slack && screen.x <= max.x + slack && screen.y >= min.y - slack && screen.y <= max.y + slack)
						++inside;
					else
						EDITOR_WARN_TAG(LOG_TAG, "Pixel ({}, {}) names '{}' whose box spans ({:.0f}, {:.0f})-({:.0f}, {:.0f}) on screen", result.x + px, result.y + py,
							EditorScene::GetName(handle), min.x, min.y, max.x, max.y);
				}
			}
			EDITOR_INFO_TAG(LOG_TAG, "Pick alignment: {} of {} sampled pixels inside their entity's projected box", inside, checked);
			Check(checked >= 3 && inside * 10 >= checked * 9, "pick ids line up with the drawn image (not flipped or offset)");

			if (!remember)
				return;

			// What clicking the most covered entity selects
			uint32_t largest = 0;
			size_t most = 0;
			for (const auto &[id, count] : pixels)
			{
				if (count > most && id != 0)
				{
					most = count;
					largest = id;
				}
			}
			const entt::entity handle = ScenePicking::Resolve(*registry, largest);
			if (handle != entt::null)
			{
				s.picked = EditorSelection::FromPick(EditorScene::GetID(handle));
				if (s.picked)
					EDITOR_INFO_TAG(LOG_TAG, "Clicking '{}' selects '{}'", EditorScene::GetName(handle), EditorSelection::Describe(*s.picked));
			}
			Check(s.picked.has_value(), "a picked entity resolves to a selectable target");
		}

		/* @brief The most covered target clicking can select (not the ground, nothing read-only), for the visibility checks. */
		std::optional<Target> VisibilityCandidate(const ScenePicking::Result &result)
		{
			entt::registry *registry = EditorScene::GetRegistry();
			if (!registry)
				return std::nullopt;
			std::map<uint32_t, size_t> pixels;
			for (const uint32_t id : result.ids)
			{
				if (id != 0)
					++pixels[id];
			}
			std::vector<std::pair<size_t, uint32_t>> order;
			for (const auto &[id, count] : pixels)
				order.emplace_back(count, id);
			std::ranges::sort(order, std::greater<>());
			for (const auto &[count, id] : order)
			{
				const entt::entity handle = ScenePicking::Resolve(*registry, id);
				if (handle == entt::null || XPlane::SceneTerrain::Contains(EditorScene::GetID(handle)))
					continue;
				if (std::optional<Target> target = EditorSelection::FromPick(EditorScene::GetID(handle)); target && !EditorSelection::IsReadOnly(*target))
					return target;
			}
			return std::nullopt;
		}

		/* @brief A pick result's pixels drawn by a target (its entities and what is below them), by the ground, and by anything else. */
		struct PixelCount
		{
			size_t target = 0;
			size_t terrain = 0;
			size_t others = 0;
		};

		PixelCount CountPixels(const ScenePicking::Result &result, const Target &target)
		{
			PixelCount count;
			entt::registry *registry = EditorScene::GetRegistry();
			if (!registry)
				return count;
			std::vector<uint64_t> entities;
			EditorSelection::CollectEntities(target, entities);
			const std::unordered_set<uint64_t> mine(entities.begin(), entities.end());
			std::map<uint32_t, int> kinds;	// 0 the target, 1 the ground, 2 anything else
			for (const uint32_t id : result.ids)
			{
				if (id == 0)
					continue;
				const auto [it, added] = kinds.try_emplace(id, 2);
				if (added)
				{
					entt::entity handle = ScenePicking::Resolve(*registry, id);
					if (handle != entt::null && XPlane::SceneTerrain::Contains(EditorScene::GetID(handle)))
						it->second = 1;
					for (int depth = 0; depth < 64 && handle != entt::null && it->second == 2; ++depth)
					{
						if (mine.contains(EditorScene::GetID(handle)))
							it->second = 0;
						const RelationshipComponent *relationship = registry->try_get<RelationshipComponent>(handle);
						handle = relationship && static_cast<uint64_t>(relationship->pParentHandle) != 0 ? Scene::TryGetEntityHandle(relationship->pParentHandle) : entt::null;
					}
				}
				++(it->second == 0 ? count.target : it->second == 1 ? count.terrain : count.others);
			}
			return count;
		}

		std::string FindProjectItem(const ProjectFile::ItemKind kind, const bool placedObject)
		{
			ProjectFile::ProjectDocument *document = EditorProjects::GetDocument();
			if (!document)
				return {};
			std::string found;
			document->GetProject().ForEachItem([&](const ProjectFile::SceneryItem &item, int)
			{
				if (item.kind != kind || item.hidden || item.locked)
					return true;
				if (kind != ProjectFile::ItemKind::Object && item.rings.empty())
					return true;
				const uint64_t entity = EditorProjects::GetPlacedEntity(item.id);
				if (entity == 0)
					return true;
				uint64_t root = 0;
				if (placedObject && !(XPlane::SceneObjects::FindObject(entity, &root) && root == entity))
					return true;
				found = item.id;
				return false;
			});
			return found;
		}

		// -------------------------------------------------------
		// Gizmo checks

		ImVec2 ScreenAdd(const ImVec2 &a, const ImVec2 &b, const float scale = 1.0f)
		{
			return { a.x + b.x * scale, a.y + b.y * scale };
		}

		/* @brief A screen position as the mouse reports it: ImGui floors mouse positions to whole pixels. */
		ImVec2 Pixel(const ImVec2 &p)
		{
			return { std::floor(p.x), std::floor(p.y) };
		}

		ImVec2 ScreenDirection(const ImVec2 &from, const ImVec2 &to)
		{
			const float dx = to.x - from.x, dy = to.y - from.y;
			const float length = std::sqrt(dx * dx + dy * dy);
			return length > 1e-4f ? ImVec2(dx / length, dy / length) : ImVec2(1.0f, 0.0f);
		}

		/* @brief A screen point turned about a center (radians, clockwise on screen for positive angles). */
		ImVec2 ScreenTurn(const ImVec2 &point, const ImVec2 &center, const double angle)
		{
			const double dx = point.x - center.x, dy = point.y - center.y;
			const double c = std::cos(angle), s = std::sin(angle);
			return { center.x + static_cast<float>(dx * c - dy * s), center.y + static_cast<float>(dx * s + dy * c) };
		}

		/* @brief Starts a scripted mouse drag on a gizmo handle (Step::GizmoDrag); next comes once it is released. */
		void StartDrag(State &s, const ViewportGizmo::Handle handle, const ImVec2 &from, const ImVec2 &mid, const ImVec2 &to, const Step next, const bool cancel = false)
		{
			s.dragHandle = handle;
			s.dragFrom = from;
			s.dragMid = mid;
			s.dragTo = to;
			s.dragNext = next;
			s.dragCancel = cancel;
			s.dragHold = false;
			s.dragRetried = false;
			s.dragPhase = 0;
			s.historyBefore = EditorHistory::GetRevision();
			s.step = Step::GizmoDrag;
		}

		/**
		 * @brief Meters from the pivot along an axis to the point whose projection lands on a screen position on the axis'
		 * line: Newton steps on the camera's projection alone (an independent check of the gizmo's ray math).
		 */
		std::optional<double> AlongAxis(const ViewportView &view, const Point3 &pivot, const Point3 &axis, const ImVec2 &screen)
		{
			const auto project = [&](const double t, ImVec2 &out) { return view.WorldToScreen({ pivot.x + axis.x * t, pivot.y + axis.y * t, pivot.z + axis.z * t }, out); };
			const double step = 1.0 / std::max(1e-6, view.PixelsPerMeter(pivot));	// About a pixel
			ImVec2 center, ahead;
			if (!project(0.0, center) || !project(step * 20.0, ahead))
				return std::nullopt;
			const ImVec2 direction = ScreenDirection(center, ahead);
			const auto along = [&](const ImVec2 &p) { return static_cast<double>((p.x - center.x) * direction.x + (p.y - center.y) * direction.y); };
			const double target = along(screen);
			double t = 0.0;
			for (int i = 0; i < 60; ++i)
			{
				ImVec2 a, b;
				if (!project(t, a) || !project(t + step, b))
					return std::nullopt;
				const double slope = (along(b) - along(a)) / step;
				if (std::abs(slope) < 1e-9)
					return std::nullopt;
				const double error = target - along(a);
				t += error / slope;
				if (std::abs(error) < 1e-4)
					break;
			}
			return t;
		}

		/* @brief The angle (radians, counter-clockwise seen from above) the cursor swept about a pivot, on the horizontal plane through it. */
		std::optional<double> SweptOnGround(const ViewportView &view, const Point3 &pivot, const ImVec2 &from, const ImVec2 &to)
		{
			Point3 a, b;
			if (!view.RayToPlane(from, pivot.y, a) || !view.RayToPlane(to, pivot.y, b))
				return std::nullopt;
			const double ax = a.x - pivot.x, az = a.z - pivot.z, bx = b.x - pivot.x, bz = b.z - pivot.z;
			// About +Y: (a x b).y = az * bx - ax * bz
			return std::atan2(az * bx - ax * bz, ax * bx + az * bz);
		}

		/* @brief Whether the view sees the ground steeply enough for a ring about the vertical to be grabbed on its plane. */
		bool SeesGround(const ViewportView &view, const Point3 &pivot)
		{
			if (view.orthographic)
				return std::abs(view.forward.y) > 0.3;
			const double dx = pivot.x - view.eye.x, dy = pivot.y - view.eye.y, dz = pivot.z - view.eye.z;
			return std::abs(dy) / std::max(1e-9, std::sqrt(dx * dx + dy * dy + dz * dz)) > 0.3;
		}

		XPlane::Point2 ItemLocal(const ProjectFile::SceneryItem &item)
		{
			return EditorProjects::GetProjection().ToLocal(item.latitude, item.longitude);
		}

		/* @brief The ground extent (meters east, meters south) of a project item's nodes. */
		std::pair<double, double> ItemExtent(const ProjectFile::SceneryItem &item)
		{
			XPlane::Bounds2 bounds;
			for (const ProjectFile::GeoRing &ring : item.rings)
				for (const ProjectFile::GeoNode &node : ring)
					bounds.Add(EditorProjects::GetProjection().ToLocal(node.latitude, node.longitude));
			return { bounds.maxX - bounds.minX, bounds.maxZ - bounds.minZ };
		}

		XPlane::Point2 PavementNode(const uint32_t pavement, const uint32_t node)
		{
			const XPlane::AirportDocument *airport = EditorAirports::GetDocument();
			if (!airport || pavement >= airport->airport.pavements.size() || airport->airport.pavements[pavement].rings.empty())
				return {};
			const std::vector<XPlane::AptNode> &nodes = airport->airport.pavements[pavement].rings[0].nodes;
			return node < nodes.size() ? XPlane::SceneAirports::GetProjection().ToLocal(nodes[node].latitude, nodes[node].longitude) : XPlane::Point2{};
		}

		XPlane::Point2 SnapshotNode(const AirportEdit::Snapshot &row, const uint32_t node)
		{
			const std::vector<XPlane::AptNodeChain> *rings = PavementRings(row);
			if (!rings || rings->empty() || node >= rings->front().nodes.size())
				return {};
			const XPlane::AptNode &apt = rings->front().nodes[node];
			return XPlane::SceneAirports::GetProjection().ToLocal(apt.latitude, apt.longitude);
		}

		// -------------------------------------------------------
		// Sign checks

		constexpr const char *SIGN_ADDED = "{@L}H{@@}{@Y}{^l}A{^r}";	// A location sign, a direction sign on its back
		constexpr const char *SIGN_CLICKED = "{@Y}B{^r}";
		constexpr const char *SIGN_UPDATED = "{@R}22-4{@Y}{^l}B";
		constexpr const char *SIGN_RESPELLED = "{@R}22-4{@Y,^l}B";		// SIGN_UPDATED's glyphs, spelled another way

		bool SameSign(const XPlane::AptSign &a, const XPlane::AptSign &b)
		{
			return a.latitude == b.latitude && a.longitude == b.longitude && a.heading == b.heading &&
				a.size == b.size && a.text == b.text && a.kit == b.kit && a.kitPadding == b.kitPadding;
		}

		const XPlane::AptSign *FindSign(const uint32_t index)
		{
			const XPlane::AirportDocument *airport = EditorAirports::GetDocument();
			return airport && index < airport->airport.signs.size() ? &airport->airport.signs[index] : nullptr;
		}

		size_t SignCount()
		{
			const XPlane::AirportDocument *airport = EditorAirports::GetDocument();
			return airport ? airport->airport.signs.size() : 0;
		}

		/* @brief A SignPlacement::SourceChange for the log. */
		const char *SourceChangeName(const SignPlacement::SourceChange change)
		{
			switch (change)
			{
				case SignPlacement::SourceChange::Same:		return "same";
				case SignPlacement::SourceChange::Shifted:	return "shifted";
				case SignPlacement::SourceChange::Edited:	return "edited";
				case SignPlacement::SourceChange::Moved:	return "moved";
				case SignPlacement::SourceChange::Gone:		return "gone";
			}
			return "?";
		}

		/* @brief The camera's heading worked out on its own: its forward (+X east, -Z north), clockwise from north. */
		double CameraHeading(const ViewportView &view)
		{
			const double heading = std::atan2(view.forward.x, -view.forward.z) * 180.0 / std::numbers::pi;
			return heading < 0.0 ? heading + 360.0 : heading;
		}

		/* @brief Degrees between two headings (0 to 180). */
		double HeadingError(const double a, const double b)
		{
			return std::abs(std::remainder(a - b, 360.0));
		}

		/* @brief Metres between a sign's position (projected) and a point of the scene, on the ground plane. */
		double SignOffset(const XPlane::AptSign &sign, const Point3 &point)
		{
			const XPlane::Point2 local = XPlane::SceneAirports::GetProjection().ToLocal(sign.latitude, sign.longitude);
			return std::hypot(local.x - point.x, local.z - point.z);
		}

		/* @brief A point of the image's upper half (whole pixels) whose ray goes above the horizon, if any. */
		std::optional<ImVec2> SkyPoint(const ViewportView &view)
		{
			const float x = std::floor(view.imageMin.x + view.imageSize.x * 0.5f);
			for (float y = view.imageMin.y + 6.0f; y < view.imageMin.y + view.imageSize.y * 0.5f; y += 8.0f)
			{
				const ImVec2 point(x, std::floor(y));
				Point3 origin, direction, hit;
				view.ScreenRay(point, origin, direction);
				if (direction.y > 0.02 && !view.RayToGround(point, hit))
					return point;
			}
			return std::nullopt;
		}

		/** @brief The run is there, plays, has aircraft and went on since the last look. */
		bool IsTrafficGoingOn(const State &s)
		{
			const XPlane::TrafficPlayback &playback = TrafficPlayer::GetPlayback();
			return TrafficPlayer::HasRun() && playback.IsPlaying() && playback.GetSeconds() > s.trafficSeconds && !TrafficPlayer::GetAircraft().empty();
		}

		/* @brief Starts a scripted left click (Step::SignClick); next comes a few frames after it is let go. */
		void StartSignClick(State &s, const ImVec2 &at, const Step next)
		{
			s.signClick = at;
			s.signNext = next;
			s.signPhase = 0;
			s.signsAtClick = SignCount();
			s.signSelection = EditorSelection::GetRevision();
			s.signHistory = EditorHistory::GetRevision();
			s.step = Step::SignClick;
		}

		// -------------------------------------------------------
		// Sign kit checks

		/* @brief A piece of the made-up kit: upright panels {x0, x1, y0, y1, z} (metres), seen from both sides. */
		std::string SelfTestKitPiece(const std::vector<std::array<float, 5>> &panels)
		{
			std::string vertices, indices;
			int count = 0;
			for (const auto &[x0, x1, y0, y1, z] : panels)
			{
				const std::array<std::pair<float, float>, 4> corners =
					{ { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 } } };
				for (const auto &[x, y] : corners)
					vertices += std::format("VT {} {} {} 0 0 1 {} {}\n", x, y, z, x, y);
				for (const int i : { 0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2 })
					indices += std::format("IDX {}\n", count + i);
				count += 4;
			}
			const int triangles = count / 4 * 12;
			return std::format("I\n800\nOBJ\n\nPOINT_COUNTS {} 0 0 {}\n", count, triangles) + vertices + indices +
				std::format("ATTR_LOD 0 3000\nTRIS 0 {}\n", triangles);
		}

		/**
		 * @brief Writes a made-up sign kit (no real kit's art or numbers): every size in one folder at 1 cm units,
		 * every glyph X-Plane's signs have but "." as one 20 cm panel, fillers, a frame with end caps and posts every
		 * 60 units.
		 */
		bool WriteSelfTestKit(const std::filesystem::path &folder, std::string &error)
		{
			std::string glyphs;
			const auto add = [&glyphs](const std::string &name, const int width)
			{
				glyphs += std::format("{}\"{}\": [\"G.obj\", {}]", glyphs.empty() ? "" : ", ", name, width);
			};
			for (const char c : std::string_view("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-*,/_"))
				add(std::string(1, c), 20);
			add("|", 4);
			for (const char *arrow : { "^u", "^d", "^l", "^r", "^lu", "^ru", "^ld", "^rd" })
				add(arrow, 30);
			add("r1", 20);
			add("r2", 40);
			add("r3", 60);
			std::string sizes;
			for (int size = 1; size <= 5; ++size)
				sizes += std::format("{}\"{}\": {{ \"folder\": \"P\", \"unit\": 0.01 }}", size > 1 ? ", " : "", size);
			const std::string run =
				"\"folder\": \"\", \"fillers\": \"fill\", \"startPad\": 4, \"endPad\": 4, \"gapBefore\": 4";
			const std::string manifest = std::format(R"({{
	"format": 1, "id": "sedx-selftest-kit", "name": "SEDX self-test kit", "kind": "modular",
	"sizes": {{ {} }},
	"fillers": {{ "fill": [["F_5.obj", 5], ["F_1.obj", 1]] }},
	"blank": {{ "folder": "", "fillers": "fill" }},
	"glyphs": {{
		"all": {{ {} }},
		"fixed": {{ "no-entry": ["G.obj", 40], "critical": ["G.obj", 40], "safety": ["G.obj", 40],
			"hazard": ["G.obj", 40] }}
	}},
	"colors": {{
		"yellow": {{ "glyphs": "all", {} }}, "red": {{ "glyphs": "all", {} }}, "location": {{ "glyphs": "all", {} }},
		"distance": {{ "glyphs": "all", {} }}, "fixed": {{ "glyphs": "fixed", {} }}
	}},
	"spacing": {{ "defaultGap": 2 }},
	"frame": {{ "pieces": [["Frame_10.obj", 10], ["Frame_1.obj", 1]], "end": "End.obj" }},
	"support": {{ "piece": "Post.obj", "spacing": 60, "inset": 5, "minCount": 2 }}
}}
)", sizes, glyphs, run, run, run, run, run);

			const std::vector<std::pair<std::string, std::string>> files =
			{
				{ "signkit.json", manifest },
				{ "P/G.obj", SelfTestKitPiece({ { 0.0f, 0.2f, 0.3f, 0.6f, 0.05f } }) },
				{ "P/F_1.obj", SelfTestKitPiece({ { 0.0f, 0.01f, 0.3f, 0.6f, 0.05f } }) },
				{ "P/F_5.obj", SelfTestKitPiece({ { 0.0f, 0.05f, 0.3f, 0.6f, 0.05f } }) },
				{ "P/Frame_1.obj", SelfTestKitPiece({ { 0.0f, 0.01f, 0.25f, 0.65f, 0.0f } }) },
				{ "P/Frame_10.obj", SelfTestKitPiece({ { 0.0f, 0.1f, 0.25f, 0.65f, 0.0f } }) },
				{ "P/End.obj", SelfTestKitPiece({ { -0.02f, 0.0f, 0.25f, 0.65f, 0.0f } }) },
				{ "P/Post.obj", SelfTestKitPiece({ { -0.02f, 0.02f, 0.0f, 0.3f, 0.0f } }) }
			};
			std::error_code ec;
			std::filesystem::create_directories(folder / "P", ec);
			for (const auto &[name, text] : files)
			{
				std::ofstream file(folder / name, std::ios::binary);
				file << text;
				if (!file)
				{
					error = "could not write " + (folder / name).string();
					return false;
				}
			}
			return true;
		}

		/* @brief The objects a sign placed: its merged kit sign (a private asset), then its supports. */
		struct KitSignObjects
		{
			uint64_t sign = 0;
			std::vector<uint64_t> supports;
			std::vector<uint64_t> all;
		};

		KitSignObjects FindKitSignObjects(const uint32_t index)
		{
			KitSignObjects found;
			XPlane::SceneAirports::FindRowObjects(AirportElementKind::Sign, index, found.all);
			for (const uint64_t id : found.all)
			{
				const XPlane::XPlaneObjectComponent *object = XPlane::SceneObjects::FindObject(id);
				if (object && object->asset && object->asset->IsPrivate() && found.sign == 0)
					found.sign = id;
				else
					found.supports.push_back(id);
			}
			return found;
		}

		/* @brief An entity's world matrix (identity when it is gone). */
		xMath::Matrix WorldOf(const uint64_t id)
		{
			Entity *entity = id != 0 ? EditorScene::FindEntity(EditorScene::FindHandle(id)) : nullptr;
			return entity ? entity->GetMatrix() : xMath::Matrix::IDENTITY;
		}

		/**
		 * @brief Metres between where an object stands and where a sign's own entity puts the point `x` metres along
		 * the sign (its local +x through the entity's world transform), on the ground plane.
		 */
		double OffSign(const xMath::Matrix &sign, const xMath::Matrix &object, const float x)
		{
			return std::hypot(object.m30 - (sign.m30 + x * sign.m00), object.m32 - (sign.m32 + x * sign.m02));
		}

		/* @brief How far an object's ground-plane axes are from the sign's (turned: the object faces the other way). */
		double TurnError(const xMath::Matrix &sign, const xMath::Matrix &object, const bool turned)
		{
			const float s = turned ? -1.0f : 1.0f;
			return std::max(std::hypot(object.m00 - s * sign.m00, object.m02 - s * sign.m02),
				std::hypot(object.m20 - s * sign.m20, object.m22 - s * sign.m22));
		}

		/* @brief The kit's layout of a sign (supports and all), as the scene lays it out. */
		XPlane::SignKitLayout LayoutWithKit(const XPlane::SignKit &kit, const XPlane::AptSign &sign)
		{
			return XPlane::LayoutKitSign(kit, XPlane::ParseSignText(sign.text, kit.GetParseOptions()), sign.size,
				XPlane::GetSignKitLayoutOptions(sign));
		}

		/* @brief The supports a kit sign places as objects of their own (none when the kit merges them). */
		std::vector<XPlane::SignKitPlacement> KitSupports(const XPlane::SignKit &kit, const XPlane::AptSign &sign)
		{
			std::vector<XPlane::SignKitPlacement> supports;
			if (kit.support.merge)
				return supports;
			for (const XPlane::SignKitPlacement &placement : LayoutWithKit(kit, sign).pieces)
			{
				if (placement.part == XPlane::SignKitPart::Support)
					supports.push_back(placement);
			}
			return supports;
		}

		/**
		 * @brief The PROJECT panel's SIGN KITS without the UI, on the open (saved) project: a made-up kit imported
		 * where it is (CheckSignKitImport, AddSignKit), read with the project's kits, made the shown airport's default,
		 * refused a second time, removed, then imported again as a copy in the project folder (CopySignKitFolder);
		 * each change one undo step, all undone. The copy and the kit are deleted afterwards.
		 */
		void CheckProjectSignKits()
		{
			using namespace ProjectFile;
			ProjectDocument *document = EditorProjects::GetDocument();
			const std::filesystem::path folder = EditorProjects::GetProjectFolder();
			const std::vector<SignKitReference> before = document->GetProject().signKits;
			const std::filesystem::path kitFolder = std::filesystem::temp_directory_path() / std::format(
				"sedx-selftest-import-kit-{}", std::chrono::steady_clock::now().time_since_epoch().count());
			std::string error;
			if (!WriteSelfTestKit(kitFolder, error))
			{
				Check(false, "sign kits (project): a made-up kit is written (" + error + ")");
				return;
			}
			const auto listed = [](const std::string &id)
			{
				const ProjectDocument *open = EditorProjects::GetDocument();
				return open && std::ranges::any_of(open->GetProject().signKits, [&id](const SignKitReference &kit)
				{
					return kit.id == id;
				});
			};

			// Linked where it is
			const SignKitImport linked = CheckSignKitImport(document->GetProject(), folder, kitFolder, false);
			const std::string id = linked.kit ? linked.kit->id : std::string();
			Check(linked.CanImport() && linked.copyTo.empty() && !linked.insideProject &&
				linked.reference.folder == MakeSignKitFolderReference(kitFolder, folder), std::format("sign kits "
				"(project): a kit outside the project is imported where it is, as '{}'", linked.reference.folder));
			if (!linked.CanImport() || listed(id))
			{
				std::error_code ec;
				std::filesystem::remove_all(kitFolder, ec);
				return;
			}
			const uint64_t history = EditorHistory::GetRevision();
			const bool added = EditorProjects::AddSignKit(linked.reference);
			const ProjectSignKits *kits = EditorProjects::GetSignKits();
			const ProjectSignKit *read = kits ? kits->Find(id) : nullptr;
			Check(added && listed(id) && EditorHistory::GetRevision() == history + 1 &&
				EditorHistory::GetUndoLabel() == "Import sign kit '" + id + "'",
				"sign kits (project): Import adds it to the project's list, one undo step");
			Check(read && read->kit && read->outsideProject && read->problem.empty(), "sign kits (project): ... read "
				"with the project's kits from its folder, linked from outside the project");
			Check(!CheckSignKitImport(document->GetProject(), folder, kitFolder, false).CanImport(),
				"sign kits (project): ... and not imported twice (the panel offers Reload)");
			// read points into what a reload replaces
			const std::shared_ptr<const XPlane::SignKit> first = read ? read->kit : nullptr;
			const uint64_t steps = EditorHistory::GetRevision();
			EditorProjects::ReloadSignKits();
			kits = EditorProjects::GetSignKits();
			const ProjectSignKit *reloaded = kits ? kits->Find(id) : nullptr;
			Check(reloaded && reloaded->kit && reloaded->kit != first && EditorHistory::GetRevision() == steps,
				"sign kits (project): Reload reads it again (no undo step)");

			// Its row's Reload reads only it again: the project's other kits stay the same objects
			std::map<std::string, std::shared_ptr<const XPlane::SignKit>> others;
			if (kits)
			{
				for (const auto &[otherId, entry] : kits->kits)
				{
					if (otherId != id)
						others.emplace(otherId, entry.kit);
				}
			}
			const std::shared_ptr<const XPlane::SignKit> second = reloaded ? reloaded->kit : nullptr;
			const bool alone = EditorProjects::ReloadSignKit(id);
			kits = EditorProjects::GetSignKits();
			const ProjectSignKit *rowReloaded = kits ? kits->Find(id) : nullptr;
			const bool othersKept = kits && std::ranges::all_of(others, [kits](const auto &other)
			{
				const ProjectSignKit *entry = kits->Find(other.first);
				return entry && entry->kit == other.second;
			});
			Check(alone && rowReloaded && rowReloaded->kit && rowReloaded->kit != second && othersKept &&
				EditorHistory::GetRevision() == steps, std::format("sign kits (project): its row's Reload reads only "
				"it again ({} other kit(s) kept as they were)", others.size()));

			// The shown airport's default, and back
			const ProjectAirport *shown = EditorProjects::GetShownProjectAirport();
			if (shown)
			{
				const std::string airport = shown->airport.id;
				const std::string old = shown->defaultSignKit;
				const bool set = EditorProjects::SetDefaultSignKit(airport, id);
				const EditorProjects::SignKitUse use = EditorProjects::GetSignKitUse(id);
				Check(set && EditorProjects::GetShownProjectAirport()->defaultSignKit == id &&
					std::ranges::find(use.defaults, airport) != use.defaults.end(), std::format("sign kits (project): "
					"Make airport default sets {}'s default kit ({} of its signs would draw with it)", airport,
					use.signs));
				Check(EditorHistory::Undo() && EditorProjects::GetShownProjectAirport()->defaultSignKit == old,
					"sign kits (project): ... Undo puts the old default back");
			}

			// Removed, put back, then the import undone
			const bool removed = EditorProjects::RemoveSignKit(id);
			Check(removed && !listed(id) && EditorHistory::GetUndoLabel() == "Remove sign kit '" + id + "'",
				"sign kits (project): Remove from project takes it off the list, one undo step");
			Check(EditorHistory::Undo() && listed(id), "sign kits (project): ... Undo lists it again");
			Check(EditorHistory::Undo() && document->GetProject().signKits == before,
				"sign kits (project): Undo of the import leaves the list as it was");

			// Copied into the project
			const SignKitImport copied = CheckSignKitImport(document->GetProject(), folder, kitFolder, true);
			const std::string expected = std::string(SIGN_KIT_COPY_FOLDER) + "/" + id;
			Check(copied.CanImport() && copied.reference.folder == expected && !copied.copyTo.empty(), std::format(
				"sign kits (project): Copy into project copies it to {}", VFS::ToUtf8(copied.copyTo)));
			SignKitCopyProgress progress;
			std::string copyError;
			const bool copiedOk = copied.CanImport() && CopySignKitFolder(copied.folder, copied.copyTo, &progress,
				&copyError);
			std::error_code ec;
			Check(copiedOk && std::filesystem::is_regular_file(copied.copyTo / "signkit.json", ec) &&
				progress.files.load() == progress.totalFiles.load() && progress.totalFiles.load() > 0, std::format(
				"sign kits (project): ... every file copied ({} of {}){}", progress.files.load(),
				progress.totalFiles.load(), copyError.empty() ? std::string() : ": " + copyError));
			if (copiedOk)
			{
				Check(EditorProjects::AddSignKit(copied.reference), "sign kits (project): ... the copy is listed");
				kits = EditorProjects::GetSignKits();
				const ProjectSignKit *copy = kits ? kits->Find(id) : nullptr;
				Check(copy && copy->kit && !copy->outsideProject, "sign kits (project): ... and read from the project "
					"folder");
				const SignKitImport again = CheckSignKitImport(document->GetProject(), folder, kitFolder, true);
				Check(std::ranges::find(again.issues, SignKitImportIssue::CopyExists) != again.issues.end(),
					"sign kits (project): ... a second copy is refused: its folder exists");
				Check(EditorHistory::Undo() && document->GetProject().signKits == before,
					"sign kits (project): ... Undo leaves the list as it was");
				std::filesystem::remove_all(copied.copyTo, ec);
				const std::filesystem::path copies = folder / SIGN_KIT_COPY_FOLDER;
				if (std::filesystem::is_empty(copies, ec))
					std::filesystem::remove(copies, ec);
			}
			std::filesystem::remove_all(kitFolder, ec);
		}

		/**
		 * @brief The SIGN EDITOR with a sign kit, without its UI, on a sign drawn with the kit: Place in scene writes
		 * the working sign's kit and padding (AddSign, what the armed click calls; IsPlacedRow knows the row by them);
		 * Update selected sign changes only the kit, or only the padding, in one undo step and keeps the text as
		 * written; a kit sign loaded from the scene (SignEditorPanel::MakeSceneSign) keeps its kit and padding; the kit
		 * preview the views draw (SignPreview::BuildKitSign) has one glyph span per glyph, left to right in reading
		 * order on both faces, where the layout puts its piece; the palette greys a glyph the kit has no art for.
		 * Everything it changes is undone.
		 */
		void CheckSignEditorKits(EditorContext *context, const XPlane::SignKit &kit, const std::string &kitId,
			const uint32_t index)
		{
			using XPlane::AptSignKitPadding;
			const XPlane::AptSign *found = FindSign(index);
			if (!found)
			{
				Check(false, "sign kits (SIGN EDITOR): the sign is there");
				return;
			}
			const XPlane::AptSign sign = *found;
			const auto row = [index]()
			{
				const XPlane::AptSign *now = FindSign(index);
				return now ? *now : XPlane::AptSign{};
			};

			// Place in scene: the new sign has the working sign's kit and padding, one undo step
			const size_t count = SignCount();
			uint64_t history = EditorHistory::GetRevision();
			const bool added = SignPlacement::AddSign(context, sign.latitude + 0.00002, sign.longitude, sign.heading,
				sign.text, sign.size, kitId, AptSignKitPadding::Start);
			const XPlane::AptSign *placed = added ? FindSign(static_cast<uint32_t>(count)) : nullptr;
			Check(placed && placed->kit == kitId && placed->kitPadding == AptSignKitPadding::Start &&
				placed->text == sign.text && EditorHistory::GetRevision() == history + 1 &&
				EditorHistory::GetUndoLabel() == "Add sign", "sign kits (SIGN EDITOR): Place in scene writes the "
				"working sign's kit and padding (one undo step)");
			if (placed)
			{
				const XPlane::AirportDocument *document = EditorAirports::GetDocument();
				SignPlacement::PlacedSign mine{ document, document->airport.id, static_cast<uint32_t>(count), sign.text,
					sign.size, kitId, AptSignKitPadding::Start };
				const bool own = SignPlacement::IsPlacedRow(mine);
				mine.kitPadding = AptSignKitPadding::End;
				Check(own && !SignPlacement::IsPlacedRow(mine), "sign kits (SIGN EDITOR): ... the panel takes that row "
					"as its sign only while it has the kit and padding placed");
			}
			Check(added && EditorHistory::Undo() && SignCount() == count, "sign kits (SIGN EDITOR): ... and Undo takes "
				"it away");

			// Update selected sign: only another kit (X-Plane's sign), then only another padding, then text and kit
			history = EditorHistory::GetRevision();
			const bool kitOnly = SignPlacement::UpdateSign(index, sign.text, sign.size, XPlane::XPLANE_SIGN_KIT_ID,
				sign.kitPadding);
			XPlane::AptSign now = row();
			Check(kitOnly && now.kit == XPlane::XPLANE_SIGN_KIT_ID && now.text == sign.text && now.size == sign.size &&
				now.kitPadding == sign.kitPadding && EditorHistory::GetRevision() == history + 1 &&
				EditorHistory::GetUndoLabel() == "Edit sign kit", "sign kits (SIGN EDITOR): Update selected sign with "
				"only another kit is one undo step, \"Edit sign kit\", the text kept as written");
			const bool same = SignPlacement::ShowsAlready(index, sign.text, sign.size, XPlane::XPLANE_SIGN_KIT_ID,
				sign.kitPadding) &&
				!SignPlacement::ShowsAlready(index, sign.text, sign.size, sign.kit, sign.kitPadding);
			Check(same && !SignPlacement::UpdateSign(index, sign.text, sign.size, XPlane::XPLANE_SIGN_KIT_ID,
				sign.kitPadding) && EditorHistory::GetRevision() == history + 1, "sign kits (SIGN EDITOR): ... the "
				"same kit again records nothing");
			Check(kitOnly && EditorHistory::Undo() && SameSign(row(), sign), "sign kits (SIGN EDITOR): ... Undo puts "
				"the kit back, the row bit for bit");

			const AptSignKitPadding otherPadding = sign.kitPadding == AptSignKitPadding::End ?
				AptSignKitPadding::Start : AptSignKitPadding::End;
			history = EditorHistory::GetRevision();
			const bool paddingOnly = SignPlacement::UpdateSign(index, sign.text, sign.size, sign.kit, otherPadding);
			now = row();
			Check(paddingOnly && now.kitPadding == otherPadding && now.kit == sign.kit && now.text == sign.text &&
				EditorHistory::GetRevision() == history + 1 && EditorHistory::GetUndoLabel() == "Edit sign padding",
				"sign kits (SIGN EDITOR): ... only another padding, one undo step, \"Edit sign padding\"");
			Check(paddingOnly && EditorHistory::Undo() && SameSign(row(), sign), "sign kits (SIGN EDITOR): ... Undo");

			history = EditorHistory::GetRevision();
			const bool both = SignPlacement::UpdateSign(index, SIGN_CLICKED, 2, kitId, AptSignKitPadding::Start);
			now = row();
			Check(both && now.text == SIGN_CLICKED && now.size == 2 && now.kit == kitId &&
				now.kitPadding == AptSignKitPadding::Start && EditorHistory::GetRevision() == history + 1 &&
				EditorHistory::GetUndoLabel() == "Edit sign", "sign kits (SIGN EDITOR): ... text, size and kit at "
				"once, one undo step, \"Edit sign\"");
			Check(both && EditorHistory::Undo() && SameSign(row(), sign), "sign kits (SIGN EDITOR): ... Undo");

			// Loading a kit sign from the scene into the panel (Currently editing) keeps its kit and padding
			const bool set = SignPlacement::SetSignKit(index, kitId, AptSignKitPadding::End);
			const std::optional<SignEditorPanel::WorkingSign> loaded = SignEditorPanel::MakeSceneSign(index);
			Check(set && loaded && loaded->kit == kitId && loaded->kitPadding == AptSignKitPadding::End &&
				loaded->text == sign.text && loaded->size == sign.size && loaded->source &&
				loaded->source->index == index && loaded->source->row.kit == kitId, "sign kits (SIGN EDITOR): a kit "
				"sign loaded from the scene keeps its kit and padding");
			Check(set && EditorHistory::Undo() && SameSign(row(), sign), "sign kits (SIGN EDITOR): ... (Undo)");

			// The kit preview: one span per glyph of each face, left to right as it reads, at its piece's place
			XPlane::SignKitPieceCache cache;
			const XPlane::SignText text = XPlane::ParseSignText(SIGN_ADDED, kit.GetParseOptions());
			float hAtStart = 0.0f, hAtEnd = 0.0f;
			for (const AptSignKitPadding padding : { AptSignKitPadding::Start, AptSignKitPadding::End })
			{
				const SignPreview::KitSign preview = SignPreview::BuildKitSign(kit, kitId, text, 2, padding, cache);
				const XPlane::SignKitElevation &views = preview.elevation;
				bool mapped = preview.problems.empty() && !views.front.triangles.empty() &&
					!views.back.triangles.empty() && views.front.glyphs.size() == text.front.glyphs.size() &&
					views.back.glyphs.size() == text.back.glyphs.size();
				for (const XPlane::SignKitView *view : { &views.front, &views.back })
				{
					for (size_t i = 0; mapped && i < view->glyphs.size(); ++i)
						mapped = view->glyphs[i].glyph == i && view->glyphs[i].x1 > view->glyphs[i].x0;
				}
				for (const XPlane::SignKitPlacement &placement : preview.layout.pieces)
				{
					if (!mapped || placement.glyph < 0)
						continue;
					const XPlane::SignKitView &view = placement.back ? views.back : views.front;
					const size_t glyph = static_cast<size_t>(placement.glyph);
					const float x0 = placement.back ? -placement.x : placement.x;
					mapped = glyph < view.glyphs.size() && std::fabs(view.glyphs[glyph].x0 - x0) < 1e-4f &&
						std::fabs(view.glyphs[glyph].x1 - (x0 + placement.width)) < 1e-4f;
				}
				if (mapped)
				{
					const XPlane::SignKitGlyphSpan &h = views.front.glyphs.front();
					(padding == AptSignKitPadding::Start ? hAtStart : hAtEnd) = (h.x0 + h.x1) * 0.5f;
				}
				Check(mapped, std::format("sign kits (SIGN EDITOR): the kit preview of {} (padding {}) has one span "
					"per glyph, left to right on both faces, where the layout puts its piece ({} + {} triangles){}",
					SIGN_ADDED, padding == AptSignKitPadding::Start ? "start" : "end", views.front.triangles.size(),
					views.back.triangles.size(), preview.problems.empty() ? std::string() :
					": " + preview.problems.front()));
			}
			Check(hAtStart > hAtEnd, std::format("sign kits (SIGN EDITOR): ... the shorter front padded at its start "
				"puts its H to the right ({:.3f} m), at its end to the left ({:.3f} m)", hAtStart, hAtEnd));

			// The palette greys a glyph the kit has no art for, saying why
			std::string why;
			const bool greyed = !XPlane::CanKitShowGlyph(kit, ".", XPlane::SignColor::Yellow, 2, &why) &&
				why.find("'.'") != std::string::npos && XPlane::CanKitShowGlyph(kit, "A", XPlane::SignColor::Yellow, 2);
			Check(greyed, std::format("sign kits (SIGN EDITOR): the palette greys '.', which the kit can't show "
				"(\"{}\")", why));
		}

		/* @brief True when every entity is hidden (in the tree: itself or a parent). */
		bool AllHidden(const std::vector<uint64_t> &ids)
		{
			return !ids.empty() && std::ranges::all_of(ids, [](const uint64_t id)
			{
				Entity *entity = EditorScene::FindEntity(EditorScene::FindHandle(id));
				return entity && entity->IsHiddenInTree();
			});
		}

		/* @brief True when no entity is hidden. */
		bool NoneHidden(const std::vector<uint64_t> &ids)
		{
			return std::ranges::none_of(ids, [](const uint64_t id)
			{
				Entity *entity = EditorScene::FindEntity(EditorScene::FindHandle(id));
				return !entity || entity->IsHiddenInTree();
			});
		}
	}

	void Enable()
	{
		S().enabled = true;
	}

	void EnableShowcase()
	{
		S().showcase = true;
	}

	void EnableFacadeShowcase()
	{
		S().facadeShowcase = true;
	}

	void EnableGizmoTests(const bool showcase)
	{
		S().gizmoOnly = true;
		S().gizmoShowcase = showcase;
	}

	void EnableSignTests()
	{
		S().signOnly = true;
	}

	void EnableTrafficTests()
	{
		S().trafficOnly = true;
	}

	bool IsEnabled()
	{
		return S().enabled;
	}

	void Tick(EditorContext *context, const ViewportView &view, const float renderWidth, const float renderHeight)
	{
		State &s = S();
		if (!s.enabled || s.step == Step::Done || !view.valid)
			return;
		++s.frames;
		// Every frame while the large polygon is edited counts, waiting ones included (that is when its scenery rebuilds)
		if (s.step == Step::LargePolygonEdit || s.step == Step::LargePolygonCheck)
			s.largeWorstFrame = std::max(s.largeWorstFrame, ImGui::GetIO().DeltaTime);
		if (s.wait > 0)
		{
			--s.wait;
			return;
		}

		const XPlane::GeoProjection &projectProjection = EditorProjects::GetProjection();
		switch (s.step)
		{
			case Step::WaitScene:
			{
				// Settled: a project or airport open (they wait for the library scan), nothing loading and the scene's
				// structure unchanged for a few seconds
				const uint64_t structure = Scene::GetStructureVersion();
				const bool opened = EditorProjects::GetDocument() != nullptr || EditorAirports::GetDocument() != nullptr || s.frames > 6000;
				s.stableFrames = (opened && structure == s.structure && XPlane::SceneObjects::GetLoadingObjectCount() == 0) ? s.stableFrames + 1 : 0;
				s.structure = structure;
				if (s.frames > 300 && s.stableFrames > 180)
				{
					const ProjectFile::ProjectDocument *project = EditorProjects::GetDocument();
					s.hadRecovery = project && project->GetRecovery().has_value();
					EDITOR_INFO_TAG(LOG_TAG, "Scene settled after {} frames: starting", s.frames);
					s.step = s.trafficOnly ? Step::Traffic : (s.signOnly ? Step::SignBegin : (s.gizmoOnly ? Step::GizmoBegin : Step::Pick));
				}
				break;
			}

			case Step::Pick:
			{
				// The viewport camera survives Delete, from the outliner or with the camera selected (issue 80)
				uint64_t camera = 0;
				if (entt::registry *registry = EditorScene::GetRegistry())
				{
					for (const entt::entity handle : registry->view<CameraComponent>())
					{
						if (EditorScene::IsViewportCamera(handle))
							camera = EditorScene::GetID(handle);
					}
				}
				Check(camera != 0 && !EditorScene::Destroy(camera) && EditorScene::FindHandle(camera) != entt::null, "the viewport camera can't be destroyed");
				if (const std::optional<EditorSelection::Target> target = camera != 0 ? EditorSelection::FromEntity(camera) : std::nullopt)
				{
					EditorSelection::Select(context, *target, EditorSelection::Mode::Replace);
					const bool deleted = EditorTools::DeleteSelection(context);
					Check(!deleted && EditorSelection::Get().size() == 1, "deleting only the viewport camera deletes nothing and keeps the selection");
				}
				Check(camera != 0 && EditorScene::FindHandle(camera) != entt::null && EditorCamera::Get() != nullptr, "the viewport camera survives deleting it while selected");
				EditorSelection::Clear(context);

				s.ticket = ScenePicking::Request(0, 0, static_cast<uint32_t>(renderWidth), static_cast<uint32_t>(renderHeight));
				s.step = Step::WaitPick;
				break;
			}

			case Step::WaitPick:
			{
				ScenePicking::Result result;
				if (!ScenePicking::TryGetResult(s.ticket, result))
				{
					if (s.frames > 6000)
					{
						Check(false, "pick readback arrived");
						s.step = Step::ItemMove;
					}
					break;
				}
				// An empty readback may only mean nothing was drawn yet (streaming, culling warming up): retry a few times
				if (std::ranges::none_of(result.ids, [](const uint32_t id) { return id != 0; }) && ++s.pickAttempts < 4)
				{
					const GpuScene::Stats &gpu = GpuScene::GetStats();
					EDITOR_WARN_TAG(LOG_TAG, "Pick readback {} came back empty (GPU scene {} instances, {} visible): retrying", s.pickAttempts, gpu.instances, gpu.visibleInstances);
					s.wait = 120;
					s.step = Step::Pick;
					break;
				}
				CheckPicks(view, result, renderWidth, renderHeight);
				s.visTarget = VisibilityCandidate(result);
				s.step = Step::Visibility;
				break;
			}

			case Step::Visibility:
			{
				// Hide, lock and isolate (issue 104) on the most covered selectable target, each checked against a new pick
				if (!s.visTarget)
				{
					Check(false, "visibility: a target to hide, lock and isolate");
					s.step = Step::OrthoTop;
					break;
				}
				const Target target = *s.visTarget;
				const ProjectFile::ProjectDocument *project = EditorProjects::GetDocument();
				const auto takePick = [&s](ScenePicking::Result &result)
				{
					if (ScenePicking::TryGetResult(s.visTicket, result))
					{
						s.visFrames = 0;
						return true;
					}
					if (++s.visFrames > 600)
					{
						Check(false, "visibility: pick readback arrived");
						s.visPhase = 99;
					}
					return false;
				};
				switch (s.visPhase)
				{
					case 0:
					{
						EDITOR_INFO_TAG(LOG_TAG, "Visibility checks on '{}'", EditorSelection::Describe(target));
						EditorSelection::Select(context, target);
						EditorVisibility::HideSelected(context);
						Check(EditorVisibility::IsHidden(target), "visibility: Hide Selected hides the selection");
						Check(!EditorSelection::IsSelected(target), "visibility: what is hidden leaves the selection");
						if (project)
							Check(!project->GetProject().view.hidden.empty(), "visibility: the project saves what is hidden");
						s.wait = 10;	// The GPU scene takes the change, then the pick pass draws without it
						s.visPhase = 1;
						break;
					}
					case 1:
					case 3:
						s.visTicket = ScenePicking::Request(0, 0, static_cast<uint32_t>(renderWidth), static_cast<uint32_t>(renderHeight));
						++s.visPhase;
						break;
					case 2:
					{
						ScenePicking::Result result;
						if (!takePick(result))
							break;
						const PixelCount hidden = CountPixels(result, target);
						EDITOR_INFO_TAG(LOG_TAG, "Hidden: {} target pixels, {} ground, {} others", hidden.target, hidden.terrain, hidden.others);
						Check(hidden.target == 0, "visibility: a hidden target isn't drawn or picked");

						// Something parented under it afterwards is hidden with it (Scene::ParentChanged); the hide reached
						// the entities on the frame after Hide Selected (EditorVisibility::Tick)
						std::vector<uint64_t> entities;
						EditorSelection::CollectEntities(target, entities);
						Entity parent = entities.empty() ? Entity() : Scene::TryGetEntityWithUUID(UUID(entities.front()));
						Check(parent && parent.IsHiddenInTree(), "visibility: the hidden target's entities are hidden");
						if (parent)
						{
							Entity child = Scene::CreateEntity("Visibility self-test child");
							Check(child && !child.IsHiddenInTree(), "visibility: a new root entity isn't hidden");
							if (child)
							{
								child.SetParent(parent);
								Check(child.IsHiddenInTree(), "visibility: an entity parented under a hidden one is hidden too");

								// ...and shown again when it moves out from under it, off the hidden parent's list
								Entity other = Scene::CreateEntity("Visibility self-test other parent");
								if (other)
								{
									child.SetParent(other);
									const UUID childId = child.GetUUID();
									const std::vector<UUID> &left = parent.GetComponent<RelationshipComponent>().pChildren;
									Check(!child.IsHiddenInTree() && std::ranges::find(left, childId) == left.end(),
										"visibility: an entity moved out from under a hidden one is shown, and off its list");
									EditorScene::Destroy(EditorScene::GetID(static_cast<entt::entity>(other)));	// Takes the child with it
								}
								else
								{
									EditorScene::Destroy(EditorScene::GetID(static_cast<entt::entity>(child)));
								}
							}
						}

						EditorVisibility::ShowAll(context);
						Check(!EditorVisibility::IsHidden(target), "visibility: Show All shows it again");
						EditorHistory::Undo();
						Check(EditorVisibility::IsHidden(target), "visibility: undoing Show All hides it again");
						EditorHistory::Redo();
						Check(!EditorVisibility::IsHidden(target) && !EditorVisibility::AnyHidden(), "visibility: redoing it shows it");
						if (project)
							Check(project->GetProject().view.hidden.empty(), "visibility: the project saves nothing hidden once everything is shown");

						EditorSelection::Select(context, target);
						EditorVisibility::LockSelected(context);
						Check(EditorVisibility::IsLocked(target) && EditorSelection::IsReadOnly(target), "visibility: a locked target is read-only to the tools");
						Check(!EditorTools::DeleteSelection(context) && EditorSelection::Resolve(target) != 0, "visibility: Delete leaves a locked target alone");
						EditorVisibility::UnlockAll(context);
						Check(!EditorVisibility::IsLocked(target), "visibility: Unlock All unlocks it");

						EditorSelection::Select(context, target);
						EditorVisibility::Isolate(context);
						Check(EditorVisibility::IsIsolating(), "visibility: Isolate Selection isolates");
						s.wait = 10;
						s.visPhase = 3;
						break;
					}
					case 4:
					{
						ScenePicking::Result result;
						if (!takePick(result))
							break;
						const PixelCount isolated = CountPixels(result, target);
						EDITOR_INFO_TAG(LOG_TAG, "Isolated: {} target pixels, {} ground, {} others", isolated.target, isolated.terrain, isolated.others);
						Check(isolated.target > 0, "visibility: an isolated target is still drawn");
						Check(isolated.others == 0, "visibility: isolation draws only the selection and the ground");
						EditorVisibility::ExitIsolation();
						Check(!EditorVisibility::IsIsolating() && !EditorVisibility::AnyHidden(), "visibility: ending isolation shows everything again");
						EditorSelection::Clear(context);
						s.wait = 10;
						s.visPhase = 99;
						break;
					}
					default:
						s.step = Step::OutlinerIds;
						break;
				}
				break;
			}

			case Step::OutlinerIds:
			{
				// Issues 114 and 115: each OUTLINER row's eye and lock buttons used to share one ImGui ID per column with
				// every other row's, so hovering one showed ImGui's "visible items with conflicting ID" error. The mouse goes
				// down the eye, lock and name columns; after each point ImGui's own check (io.ConfigDebugHighlightIdConflicts
				// counts the items that have the hovered item's ID) must find no other item with it
				ImGuiContext &g = *GImGui;
				const auto finish = [&s]()
				{
					UI::SetScriptedMouse(std::nullopt);
					if (ImGuiWindow *focused = s.idFocused != 0 ? ImGui::FindWindowByID(s.idFocused) : nullptr)
						ImGui::FocusWindow(focused);	// The later steps' scripted keys go where they did before
					s.wait = 10;
					s.step = Step::ToolbarIds;
				};
				if (s.idPhase == 0)
				{
					s.idFocused = g.NavWindow ? g.NavWindow->ID : 0;
					ImGui::SetWindowFocus("OUTLINER###Outliner");	// Its tab in front when it shares a dock
					s.idPhase = 1;
					s.wait = 5;
					break;
				}
				if (s.idPhase == 1)
				{
					// The row list: a child window of the panel, drawn only while the panel's tab is showing
					const ImGuiWindow *list = nullptr;
					for (const ImGuiWindow *window : g.Windows)
					{
						if ((window->Flags & ImGuiWindowFlags_ChildWindow) && (window->Active || window->WasActive) && std::strstr(window->Name, "###Outliner/##OutlinerList"))
							list = window;
					}
					Check(g.IO.ConfigDebugHighlightIdConflicts, "outliner IDs: ImGui's ID conflict check is on");
					Check(list != nullptr && list->InnerRect.GetHeight() > ImGui::GetTextLineHeight() * 3.0f, "outliner IDs: the OUTLINER's rows are showing");
					if (!list || list->InnerRect.GetHeight() <= ImGui::GetTextLineHeight() * 3.0f || !g.IO.ConfigDebugHighlightIdConflicts)
					{
						finish();
						break;
					}

					// The columns as OutlinerPanel lays them out: eye and lock one line high with a 2 px gap (at 100 %), then
					// the rows indented past them. Points half a line apart down the first rows, snapped to pixels (ImGui
					// floors the mouse position)
					const ImGuiStyle &style = ImGui::GetStyle();
					const float line = ImGui::GetTextLineHeight();
					const float gap = 2.0f * style.FontScaleDpi;
					const ImVec2 start = list->DC.CursorStartPos;
					const float columns[3] = { start.x + gap + line * 0.5f, start.x + gap * 2.0f + line * 1.5f, start.x + line * 2.0f + gap * 3.0f + line * 2.5f };
					const float bottom = std::min(list->InnerRect.Max.y - 2.0f, start.y + 10.0f * (line + style.FramePadding.y * 2.0f + style.ItemSpacing.y));
					s.idWindow = list->ID;
					s.idPoints.clear();
					for (int column = 0; column < 3; ++column)
					{
						for (float y = start.y + 1.0f; y < bottom; y += std::max(2.0f, std::floor(line * 0.5f)))
							s.idPoints.emplace_back(ImVec2(std::floor(columns[column]), std::floor(y)), column);
					}
					EDITOR_INFO_TAG(LOG_TAG, "Outliner IDs: {} points down the eye, lock and name columns", s.idPoints.size());
					s.idPhase = 2;
					break;
				}
				if (s.idPhase == 2)
				{
					if (s.idPoint >= s.idPoints.size())
					{
						static constexpr const char *COLUMN_NAMES[3] = { "eye", "lock", "name" };
						EDITOR_INFO_TAG(LOG_TAG, "Outliner IDs: {} / {} / {} points over an eye / lock / name, {} with a conflicting ID",
							s.idHovered[0], s.idHovered[1], s.idHovered[2], s.idConflicts);
						for (int column = 0; column < 3; ++column)
							Check(s.idHovered[column] >= 2, std::format("outliner IDs: the mouse hovered the {} column of more than one row", COLUMN_NAMES[column]));
						Check(s.idConflicts == 0, "outliner IDs: no OUTLINER item shares the hovered one's ImGui ID (issues 114, 115)");
						finish();
						break;
					}
					UI::SetScriptedMouse(s.idPoints[s.idPoint].first, false);
					s.wait = 3;	// Queued next frame, hovered the one after, counted the next, reported by the following NewFrame
					s.idPhase = 3;
					break;
				}

				// The mouse has been still for a few frames: what it hovers and whether ImGui found other items with that ID
				const auto &[point, column] = s.idPoints[s.idPoint];
				if (g.HoveredIdPreviousFrame != 0 && g.HoveredWindow && g.HoveredWindow->ID == s.idWindow)
				{
					++s.idHovered[column];
					if (g.DebugDrawIdConflictsId != 0)
					{
						if (++s.idConflicts <= 3)
							EDITOR_WARN_TAG(LOG_TAG, "Outliner IDs: at ({:.0f}, {:.0f}) the hovered item's ID 0x{:08X} is used by {} items", point.x, point.y, g.DebugDrawIdConflictsId, g.DebugDrawIdConflictsCount);
					}
				}
				++s.idPoint;
				s.idPhase = 2;
				break;
			}

			case Step::ToolbarIds:
			{
				// Issue 150: the gizmo-axes button took its ImGui ID from its icon, and with local axes that is the cube the
				// projection button shows in perspective, so hovering either showed ImGui's "conflicting ID" error. With both
				// showing the cube, the mouse goes along the viewport's toolbar; at each point ImGui's own check must find no
				// other item with the hovered item's ID
				ImGuiContext &g = *GImGui;
				TransformTool::Settings &settings = TransformTool::GetSettings();
				const auto finish = [&s, &settings]()
				{
					UI::SetScriptedMouse(std::nullopt);
					settings.localSpace = s.tbLocalBefore;
					EditorCamera::SetProjection(s.tbOrthoBefore ? CameraType::Orthographic : CameraType::Perspective);
					s.wait = 10;
					s.step = Step::OrthoTop;
				};
				if (s.tbPhase == 0)
				{
					s.tbLocalBefore = settings.localSpace;
					s.tbOrthoBefore = EditorCamera::IsProjection(CameraType::Orthographic);
					settings.localSpace = true;
					EditorCamera::SetProjection(CameraType::Perspective);
					s.tbPhase = 1;
					s.wait = 5;
					break;
				}
				if (s.tbPhase == 1)
				{
					const ImGuiWindow *toolbar = nullptr;
					for (const ImGuiWindow *window : g.Windows)
					{
						if ((window->Flags & ImGuiWindowFlags_ChildWindow) && window->Active && std::strstr(window->Name, "##ViewportToolbar"))
							toolbar = window;
					}
					Check(g.IO.ConfigDebugHighlightIdConflicts, "toolbar IDs: ImGui's ID conflict check is on");
					Check(toolbar != nullptr && toolbar->InnerRect.GetWidth() > ImGui::GetTextLineHeight() * 10.0f, "toolbar IDs: the viewport's toolbar is showing");
					if (!toolbar || toolbar->InnerRect.GetWidth() <= ImGui::GetTextLineHeight() * 10.0f || !g.IO.ConfigDebugHighlightIdConflicts)
					{
						finish();
						break;
					}

					// Points every few pixels across the strip's middle, snapped to pixels (ImGui floors the mouse position)
					const float y = std::floor((toolbar->InnerRect.Min.y + toolbar->InnerRect.Max.y) * 0.5f);
					const float step = std::max(3.0f, std::floor(ImGui::GetTextLineHeight() * 0.25f));
					s.tbWindow = toolbar->ID;
					s.tbPoints.clear();
					for (float x = toolbar->InnerRect.Min.x + 1.0f; x < toolbar->InnerRect.Max.x - 1.0f; x += step)
						s.tbPoints.emplace_back(std::floor(x), y);
					EDITOR_INFO_TAG(LOG_TAG, "Toolbar IDs: {} points along the viewport's toolbar", s.tbPoints.size());
					s.tbPhase = 2;
					break;
				}
				if (s.tbPhase == 2)
				{
					if (s.tbPoint >= s.tbPoints.size())
					{
						EDITOR_INFO_TAG(LOG_TAG, "Toolbar IDs: {} points over a button, {} with a conflicting ID", s.tbHovered, s.tbConflicts);
						Check(s.tbHovered >= 8, "toolbar IDs: the mouse hovered the toolbar's buttons");
						Check(s.tbConflicts == 0, "toolbar IDs: no viewport toolbar button shares the hovered one's ImGui ID (issue 150)");
						finish();
						break;
					}
					UI::SetScriptedMouse(s.tbPoints[s.tbPoint], false);
					s.wait = 3;	// Queued next frame, hovered the one after, counted the next, reported by the following NewFrame
					s.tbPhase = 3;
					break;
				}

				// The mouse has been still for a few frames: what it hovers and whether ImGui found other items with that ID
				const ImVec2 &point = s.tbPoints[s.tbPoint];
				if (g.HoveredIdPreviousFrame != 0 && g.HoveredWindow && g.HoveredWindow->ID == s.tbWindow)
				{
					++s.tbHovered;
					if (g.DebugDrawIdConflictsId != 0)
					{
						if (++s.tbConflicts <= 3)
							EDITOR_WARN_TAG(LOG_TAG, "Toolbar IDs: at ({:.0f}, {:.0f}) the hovered item's ID 0x{:08X} is used by {} items", point.x, point.y, g.DebugDrawIdConflictsId, g.DebugDrawIdConflictsCount);
					}
				}
				++s.tbPoint;
				s.tbPhase = 2;
				break;
			}

			case Step::OrthoTop:
			{
				// Numpad 7 then 5: straight down, orthographic. The renderer's projection must match the tools' (picks line up)
				ViewportCamera::Rig rig;
				if (!EditorCamera::GetRig(rig))
				{
					s.step = Step::ItemMove;
					break;
				}
				s.rigBefore = rig;
				double yaw = 0.0, pitch = 0.0;
				ViewportCamera::GetPresetDirection(ViewportCamera::ViewPreset::Top, yaw, pitch);
				rig.yaw = yaw;
				rig.pitch = pitch;
				rig.preset = ViewportCamera::ViewPreset::Top;
				rig.orthographic = true;
				EditorCamera::SetRig(rig);
				s.pickAttempts = 0;
				s.wait = 90;
				s.step = Step::OrthoPick;
				break;
			}

			case Step::OrthoPick:
			{
				Check(view.orthographic && EditorCamera::IsProjection(CameraType::Orthographic) && EditorCamera::GetViewPreset() == ViewportCamera::ViewPreset::Top,
					"orthographic top view (numpad 7 + 5)");
				Check(std::abs(view.forward.y + 1.0) < 1e-6 && std::abs(view.up.z + 1.0) < 1e-6, "the top view looks straight down with north up");

				// A ground point under the middle of the image comes back to the same pixel, and a meter covers the same
				// pixels wherever it is (parallel projection)
				const ImVec2 middle(view.imageMin.x + view.imageSize.x * 0.5f, view.imageMin.y + view.imageSize.y * 0.5f);
				Point3 ground;
				ImVec2 back;
				const bool hit = view.RayToPlane(middle, 0.0, ground) && view.WorldToScreen(ground, back);
				Check(hit && std::abs(back.x - middle.x) < 0.5f && std::abs(back.y - middle.y) < 0.5f, "orthographic rays and projection agree");
				Check(std::abs(view.PixelsPerMeter(ground) - view.PixelsPerMeter({ ground.x + 500.0, ground.y + 30.0, ground.z })) < 1e-9, "orthographic scale is the same everywhere");

				s.ticket = ScenePicking::Request(0, 0, static_cast<uint32_t>(renderWidth), static_cast<uint32_t>(renderHeight));
				s.step = Step::OrthoWaitPick;
				break;
			}

			case Step::OrthoWaitPick:
			{
				ScenePicking::Result result;
				if (!ScenePicking::TryGetResult(s.ticket, result))
				{
					if (s.frames > 12000)
					{
						Check(false, "orthographic pick readback arrived");
						s.step = Step::ItemMove;
					}
					break;
				}
				if (std::ranges::none_of(result.ids, [](const uint32_t id) { return id != 0; }) && ++s.pickAttempts < 4)
				{
					s.wait = 120;
					s.ticket = ScenePicking::Request(0, 0, static_cast<uint32_t>(renderWidth), static_cast<uint32_t>(renderHeight));
					break;
				}
				EDITOR_INFO_TAG(LOG_TAG, "Orthographic top view: {:.0f} x {:.0f} m", view.halfWidth * 2.0, view.halfHeight * 2.0);
				CheckPicks(view, result, renderWidth, renderHeight, false);
				if (s.rigBefore)
					EditorCamera::SetRig(*s.rigBefore);
				s.wait = 60;
				s.datarefPhase = 0;
				s.datarefWaitFrames = 0;
				s.flyPhase = 0;
				s.flyRig.reset();
				s.step = Step::DatarefOverrides;
				break;
			}

			case Step::DatarefOverrides:
			{
				// Testing one placement's animation leaves the other placements of the same object alone (issue 75: every
				// jetway at the airport moved with the selected one)
				const auto object = [](const uint64_t id) { return id != 0 ? XPlane::SceneObjects::FindObject(id) : nullptr; };
				const auto valueOf = [&s](const XPlane::XPlaneObjectComponent *placement)
				{
					return placement && s.datarefIndex < placement->datarefValues.size() ? placement->datarefValues[s.datarefIndex] : 1e30f;
				};
				const int phase = s.datarefPhase++;
				if (phase == 0)
				{
					// An animated placement that has loaded, and a dataref it reads with a range
					XPlane::XPlaneObjectComponent *found = nullptr;
					if (entt::registry *registry = EditorScene::GetRegistry())
					{
						auto placements = registry->view<XPlane::XPlaneObjectComponent>();
						for (const entt::entity handle : placements)
						{
							XPlane::XPlaneObjectComponent &placement = placements.get<XPlane::XPlaneObjectComponent>(handle);
							if (!placement.loaded || !placement.asset || !placement.dynamicState)
								continue;
							const std::vector<XPlane::Obj8DatarefUsage> &datarefs = placement.asset->GetData().datarefs;
							for (uint32_t i = 0; i < static_cast<uint32_t>(datarefs.size()) && !found; ++i)
							{
								const XPlane::DatarefControl *shared = XPlane::Datarefs::Find(datarefs[i].dataref.ToString());
								if (!shared || !(shared->maxValue > shared->minValue))
									continue;
								found = &placement;
								s.datarefObject = EditorScene::GetID(handle);
								s.datarefIndex = i;
								s.datarefShared = *shared;
							}
							if (found)
								break;
						}
					}
					if (!found)
					{
						EDITOR_INFO_TAG(LOG_TAG, "Per-object datarefs: no animated object is placed here: skipped");
						s.step = Step::FlyNavigation;
						break;
					}

					// A twin at the same place, under a group of its own
					s.datarefGroup = EditorScene::CreateEmpty("SelfTest dataref twins");
					XPlane::SceneObjects::PlaceOptions options;
					options.frameCamera = false;
					options.name = "SelfTest dataref twin";
					options.virtualPath = found->virtualPath;
					if (const TransformComponent *transform = EditorScene::TryGet<TransformComponent>(EditorScene::FindHandle(s.datarefObject)))
					{
						options.position[0] = transform->translation.x;
						options.position[1] = transform->translation.y;
						options.position[2] = transform->translation.z;
					}
					const std::filesystem::path file = found->asset->GetPath();
					s.datarefTwin = XPlane::SceneObjects::Place(file, options);
					Entity twin = Scene::TryGetEntityWithUUID(UUID(s.datarefTwin));
					const Entity group = Scene::TryGetEntityWithUUID(UUID(s.datarefGroup));
					if (twin && group)
						twin.SetParent(group);

					// Shared: the bottom of the range; the placement's own: three quarters up
					XPlane::DatarefControl *shared = XPlane::Datarefs::Find(s.datarefShared->key);
					shared->driver = XPlane::DatarefDriver::Value;
					shared->value = shared->minValue;
					s.datarefSharedValue = shared->minValue;
					s.datarefOwn = shared->minValue + 0.75f * (shared->maxValue - shared->minValue);
					found = object(s.datarefObject);	// Placing may have moved the components
					XPlane::DatarefOverride own;
					own.index = s.datarefIndex;
					own.control = *shared;
					own.control.value = s.datarefOwn;
					if (found)
						found->datarefOverrides.push_back(own);
					EDITOR_INFO_TAG(LOG_TAG, "Per-object datarefs: {} of {} at {:.3f} for one placement, {:.3f} shared", s.datarefShared->key,
						file.filename().string(), s.datarefOwn, s.datarefSharedValue);
					s.wait = 5;
				}
				else if (phase == 1)
				{
					XPlane::XPlaneObjectComponent *placement = object(s.datarefObject);
					const XPlane::XPlaneObjectComponent *twin = object(s.datarefTwin);
					if (twin && !twin->loaded && ++s.datarefWaitFrames < 600)
					{
						--s.datarefPhase;	// Its asset is the placement's, already loaded, but placing may still finish later
						break;
					}
					Check(twin && twin->loaded, "per-object datarefs: a second placement of the same object");
					Check(std::abs(valueOf(placement) - s.datarefOwn) < 1e-4f, "per-object datarefs: the placement follows its own value");
					Check(std::abs(valueOf(twin) - s.datarefSharedValue) < 1e-4f, "per-object datarefs: the other placement keeps the shared value");
					if (placement)
						placement->datarefOverrides.clear();
					s.wait = 5;
				}
				else
				{
					Check(std::abs(valueOf(object(s.datarefObject)) - s.datarefSharedValue) < 1e-4f, "per-object datarefs: back to the shared value once its own is dropped");

					// The shared control as it was (its range and users stay what the placements made them)
					if (XPlane::DatarefControl *shared = s.datarefShared ? XPlane::Datarefs::Find(s.datarefShared->key) : nullptr)
					{
						shared->driver = s.datarefShared->driver;
						shared->value = s.datarefShared->value;
						shared->period = s.datarefShared->period;
						shared->rate = s.datarefShared->rate;
					}
					EditorScene::Destroy(s.datarefGroup);	// The twin with it
					s.wait = 30;
					s.step = Step::FlyNavigation;
				}
				break;
			}

			case Step::FlyNavigation:
			{
				// One phase a frame: what is queued now reaches the camera on the next frame. An Alt + left drag orbits in
				// ORBIT navigation (so the scripted drag does reach the camera) and does nothing in FLY navigation, where W
				// flies forward without a mouse button
				const ImVec2 middle(std::floor(view.imageMin.x + view.imageSize.x * 0.5f), std::floor(view.imageMin.y + view.imageSize.y * 0.5f));
				const bool altOrbits = ViewportCamera::OrbitsWithAltLeft(EditorPreferences::Get().keymap);	// Not 3ds Max's (Alt + middle)
				ViewportCamera::Rig rig;
				const bool hasRig = EditorCamera::GetRig(rig);

				// However the step ends: scripted input let go, the view and navigation mode put back, the input lock too
				const auto finish = [&s]()
				{
					UI::SetScriptedKeys({});
					UI::SetScriptedMouse(std::nullopt);
					if (s.flyRig)
						EditorCamera::SetRig(*s.flyRig);	// Its navigation mode too
					if (s.flyPhase > 0)
						Camera::SetInputLocked(s.flyWasLocked);
					s.wait = 30;
					s.step = Step::Framing;
				};
				const auto turned = [&](const ViewportCamera::Rig &from) { return std::abs(std::remainder(rig.yaw - from.yaw, 6.283185307179586)) + std::abs(rig.pitch - from.pitch); };
				const auto drag = [&](const int phase)
				{
					// 0: Alt; 1 press; 2..7 move right 12 px a frame; 8 let go
					if (phase == 0)
					{
						s.flyFrom = rig;
						UI::SetScriptedKeys({ ImGuiMod_Alt });
						UI::SetScriptedMouse(middle, false);
					}
					else if (phase <= 7)
						UI::SetScriptedMouse(ImVec2(middle.x + 12.0f * static_cast<float>(std::max(0, phase - 1)), middle.y), true);
					else
					{
						UI::SetScriptedMouse(ImVec2(middle.x + 72.0f, middle.y), false);
						UI::SetScriptedKeys({});
					}
				};

				if (!hasRig)
				{
					Check(false, "fly navigation: the camera has a rig");
					finish();
					break;
				}
				const int phase = s.flyPhase++;
				if (phase == 0)
				{
					s.flyRig = rig;
					s.flyWasLocked = Camera::IsInputLocked();
					Camera::SetInputLocked(false);
					EditorCamera::SetMode(ORBIT);
					UI::SetScriptedMouse(middle, false);
				}
				else if (phase >= 1 && phase <= 9)
				{
					if (!altOrbits)
						s.flyPhase = 10;
					else
						drag(phase - 1);
				}
				else if (phase == 10)
				{
					if (altOrbits)
						Check(turned(s.flyFrom) > 0.05, "orbit navigation: an Alt + left drag orbits");
					else
						EDITOR_INFO_TAG(LOG_TAG, "Fly navigation: the 3ds Max keymap orbits with Alt + middle, which isn't scripted: checking that it doesn't orbit only");
					EditorCamera::SetRig(*s.flyRig);
					EditorCamera::SetMode(FLY);
				}
				else if (phase >= 11 && phase <= 19)
					drag(phase - 11);
				else if (phase == 20)
				{
					const double shifted = std::abs(rig.pivot.x - s.flyFrom.pivot.x) + std::abs(rig.pivot.y - s.flyFrom.pivot.y) + std::abs(rig.pivot.z - s.flyFrom.pivot.z);
					EDITOR_INFO_TAG(LOG_TAG, "Fly navigation: the Alt + left drag turned {:.3g} rad, moved the pivot {:.3g} m and the distance {:.3g} m (fly {}, from fly {})",
						turned(s.flyFrom), shifted, rig.distance - s.flyFrom.distance, rig.fly, s.flyFrom.fly);
					Check(rig.fly && turned(s.flyFrom) < 1e-6 && shifted < 1e-6 && std::abs(rig.distance - s.flyFrom.distance) < 1e-6, "fly navigation: an Alt + left drag doesn't orbit, pan or zoom");
					s.flyFrom = rig;
					s.flyFrames = 0;
					UI::SetScriptedMouse(middle, false);
					UI::SetScriptedKeys({ ImGuiKey_W });
				}
				else if (phase == 21 && ++s.flyFrames < 20)
					--s.flyPhase;	// W held for 20 frames
				else if (phase == 21)
					UI::SetScriptedKeys({});
				else if (phase == 22)
				{
					const auto forward = s.flyFrom.Forward();
					const double moved = (rig.pivot.x - s.flyFrom.pivot.x) * forward.x + (rig.pivot.y - s.flyFrom.pivot.y) * forward.y + (rig.pivot.z - s.flyFrom.pivot.z) * forward.z;
					EDITOR_INFO_TAG(LOG_TAG, "Fly navigation: W flew {:.2f} m", moved);
					Check(moved > 0.5 && turned(s.flyFrom) < 1e-6, "fly navigation: W flies forward without a mouse button");

					// An orthographic view can't fly (issue 151): orthographic returns FLY to ORBIT, FLY switches to perspective
					EditorCamera::SetProjection(CameraType::Orthographic);
					Check(EditorCamera::IsProjection(CameraType::Orthographic) && EditorCamera::IsMode(ORBIT), "fly navigation: orthographic goes back to orbit navigation");
					EditorCamera::SetMode(FLY);
					Check(EditorCamera::IsProjection(CameraType::Perspective) && EditorCamera::IsMode(FLY), "fly navigation: turning it on switches orthographic to perspective");

					// Orthographic ORBIT: the move keys' part along the view zooms instead of moving the camera unseen. The
					// arrows take the same path as right mouse + W A S D (Up is forward) and need no button
					EditorCamera::SetProjection(CameraType::Orthographic);
					EditorCamera::GetRig(s.flyFrom);
					s.flyFrames = 0;
					UI::SetScriptedMouse(middle, false);
					UI::SetScriptedKeys({ ImGuiKey_UpArrow });
				}
				else if (phase == 23 && ++s.flyFrames < 20)
					--s.flyPhase;	// Up held for 20 frames
				else if (phase == 23)
					UI::SetScriptedKeys({});
				else
				{
					const auto forward = s.flyFrom.Forward();
					const double eyeAlong = (rig.Eye().x - s.flyFrom.Eye().x) * forward.x + (rig.Eye().y - s.flyFrom.Eye().y) * forward.y + (rig.Eye().z - s.flyFrom.Eye().z) * forward.z;
					const double pivotAlong = (rig.pivot.x - s.flyFrom.pivot.x) * forward.x + (rig.pivot.y - s.flyFrom.pivot.y) * forward.y + (rig.pivot.z - s.flyFrom.pivot.z) * forward.z;
					EDITOR_INFO_TAG(LOG_TAG, "Orthographic view: Up zoomed the view height {:.2f} -> {:.2f} m, moved the pivot {:.3g} m along the view",
						s.flyFrom.OrthographicHeight(EditorCamera::GetAspect()), rig.OrthographicHeight(EditorCamera::GetAspect()), pivotAlong);
					Check(rig.orthographic && rig.distance < s.flyFrom.distance * 0.95 && std::abs(pivotAlong) < 1e-6 && eyeAlong > 0.0,
						"orthographic view: Up zooms in instead of moving the camera along the view");
					finish();
				}
				break;
			}

			case Step::Framing:
			{
				// F frames whatever is selected: a placed object, a polygon, a folder of the project, an apt.dat row, the
				// airport's groups and the airport itself (read-only in the OUTLINER: never framed before), a picked node,
				// and the F key itself pressed while a panel has the keyboard. Each case starts from the same view; once the
				// glide settles, every corner of what was framed must be on the image as the renderer draws it, filling a
				// good part of it.
				const auto finish = [&s, context]()
				{
					UI::SetScriptedKeys({});
					if (s.frameRig)
						EditorCamera::SetRig(*s.frameRig);
					Camera::SetInputLocked(s.frameWasLocked);
					NodeTool::ClearNodeSelection();
					EditorTools::SetTool(EditorTools::Tool::Select);
					EditorSelection::Clear(context);
					ImGui::SetWindowFocus("VIEWPORT###Viewport");
					s.wait = 30;
					s.step = Step::LibraryFilters;
				};

				// The modal case's modal, every frame while it is up (an ImGui modal: F is routed past it like any global shortcut)
				if (s.frameModalOpen && ImGui::BeginPopupModal(FRAMING_MODAL, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
				{
					ImGui::TextUnformatted("Tools self-test: F pressed behind this modal must not move the camera");
					if (s.frameModalClose)
					{
						ImGui::CloseCurrentPopup();
						s.frameModalOpen = false;
					}
					ImGui::EndPopup();
				}

				if (!s.framePrepared)
				{
					s.framePrepared = true;
					ViewportCamera::Rig rig;
					if (EditorCamera::GetRig(rig))
						s.frameRig = rig;
					s.frameWasLocked = Camera::IsInputLocked();
					if (const std::string object = FindProjectItem(ProjectFile::ItemKind::Object, true); !object.empty())
						s.frameCases.push_back({ "a placed project object", Target::ForItem(object) });
					if (const std::string polygon = FindProjectItem(ProjectFile::ItemKind::Polygon, false); !polygon.empty())
						s.frameCases.push_back({ "a project polygon", Target::ForItem(polygon) });
					if (ProjectFile::ProjectDocument *document = EditorProjects::GetDocument())
					{
						// A folder holding something drawn (it draws nothing itself)
						std::string folder;
						document->GetProject().ForEachItem([&folder](const ProjectFile::SceneryItem &item, int)
						{
							const auto drawn = [](const ProjectFile::SceneryItem &child) { return EditorProjects::GetPlacedEntity(child.id) != 0; };
							if (item.kind != ProjectFile::ItemKind::Group || !std::ranges::any_of(item.children, drawn))
								return true;
							folder = item.id;
							return false;
						});
						if (!folder.empty())
							s.frameCases.push_back({ "a project folder", Target::ForItem(folder) });
					}
					uint32_t pavement = ~0u;
					if (const XPlane::AirportDocument *airport = EditorAirports::GetDocument())
					{
						for (uint32_t i = 0; i < airport->airport.pavements.size() && pavement == ~0u; ++i)
							if (!airport->airport.pavements[i].rings.empty() && airport->airport.pavements[i].rings[0].nodes.size() >= 4)
								pavement = i;
					}
					if (pavement != ~0u)
						s.frameCases.push_back({ "an airport pavement row", Target::ForElement(AirportElementKind::Pavement, pavement) });
					// The airport's pavement group and its root, as the OUTLINER selects them (read-only for the tools)
					if (entt::registry *registry = EditorScene::GetRegistry())
					{
						uint64_t root = 0, group = 0;
						std::vector<Target> groups;
						for (const entt::entity handle : registry->view<XPlane::AirportElementComponent>())
						{
							const uint64_t id = EditorScene::GetID(handle);
							const XPlane::AirportElementComponent *element = XPlane::SceneAirports::FindElement(id);
							if (element && element->kind == AirportElementKind::Airport && root == 0)
								root = id;
							if (element && element->kind == AirportElementKind::Group)
							{
								groups.push_back(Target::ForEntity(id));
								if (static_cast<AirportElementKind>(element->index) == AirportElementKind::Pavement && group == 0)
									group = id;
							}
						}
						if (group != 0)
							s.frameCases.push_back({ "the airport's pavement group in the OUTLINER", Target::ForEntity(group) });
						if (root != 0)
							s.frameCases.push_back({ "the airport itself in the OUTLINER", Target::ForEntity(root) });
						// Every group of the airport at once (its DSF art and objects included): one framing walks them all
						if (groups.size() > 1)
						{
							FrameCase all{ "all " + std::to_string(groups.size()) + " of the airport's groups in the OUTLINER", groups.front() };
							all.others.assign(groups.begin() + 1, groups.end());
							s.frameCases.push_back(std::move(all));
						}
					}
					if (pavement != ~0u)
					{
						FrameCase node{ "a picked pavement node", Target::ForElement(AirportElementKind::Pavement, pavement) };
						node.node = true;
						s.frameCases.push_back(node);
					}
					// The key, from a panel: it used to work only while the viewport had the mouse or the keyboard
					if (!s.frameCases.empty())
					{
						FrameCase key = s.frameCases.front();
						key.what = "F pressed in the OUTLINER (" + key.what + ")";
						key.key = true;
						s.frameCases.push_back(key);
						FrameCase modal = s.frameCases.front();
						modal.what = "F pressed behind a modal (" + modal.what + ")";
						modal.modal = true;
						s.frameCases.push_back(modal);
					}
					EDITOR_INFO_TAG(LOG_TAG, "Framing: {} cases", s.frameCases.size());
				}

				if (s.frameCase >= s.frameCases.size())
				{
					if (s.frameCases.empty())
						EDITOR_INFO_TAG(LOG_TAG, "Framing: nothing here to frame: skipped");
					finish();
					break;
				}
				const FrameCase &frame = s.frameCases[s.frameCase];
				if (s.framePhase == 0)
				{
					// From the start view, the case's target selected (the node tool opens its sessions on the next frames)
					if (s.frameRig)
						EditorCamera::SetRig(*s.frameRig);
					NodeTool::ClearNodeSelection();
					EditorTools::SetTool(frame.node ? EditorTools::Tool::Nodes : EditorTools::Tool::Select);
					std::vector<Target> targets = { frame.target };
					targets.insert(targets.end(), frame.others.begin(), frame.others.end());
					EditorSelection::Select(context, targets);
					s.framePhase = 1;
					s.wait = 2;
					break;
				}
				if (s.framePhase == 1)
				{
					if (frame.node)
					{
						s.frameShapeBox = ViewFraming::Box();
						SelectionBounds::AddTarget(frame.target, s.frameShapeBox);
						Check(NodeTool::SelectNode(0, 0, 0, false), frame.what + ": the node tool picks it");
					}
					const auto measureStart = std::chrono::steady_clock::now();
					const bool framable = EditorTools::GetFrameBox(s.frameBox);
					s.frameMeasureMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - measureStart).count();
					Check(framable, frame.what + ": Frame Selection finds it in the scene");
					if (!framable)
					{
						++s.frameCase;
						s.framePhase = 0;
						break;
					}
					if (frame.key)
					{
						Camera::SetInputLocked(false);	// The camera's keys work only unlocked
						ImGui::SetWindowFocus("OUTLINER###Outliner");
						UI::SetScriptedKeys({ ImGuiKey_F });
					}
					else if (frame.modal)
					{
						ViewportCamera::Rig rig;
						if (EditorCamera::GetRig(rig))
							s.frameBefore = rig;
						Camera::SetInputLocked(false);
						ImGui::OpenPopup(FRAMING_MODAL);
						s.frameModalOpen = true;
						s.frameModalClose = false;
						UI::SetScriptedKeys({ ImGuiKey_F });
					}
					else
						Check(EditorTools::FrameSelection(), frame.what + ": Frame Selection moves the camera");
					s.frameFrames = 0;
					s.framePhase = 2;
					break;
				}
				if (s.framePhase == 2)
				{
					// The glide, then a few frames for the drawn view to catch up (a scripted F goes back up after a frame)
					++s.frameFrames;
					if ((frame.key || frame.modal) && s.frameFrames == 1)
					{
						if (frame.key)
							Check(!context->viewportFocused, frame.what + ": the viewport doesn't have the keyboard");
						UI::SetScriptedKeys({});
					}
					if ((EditorCamera::IsAnimating() || s.frameFrames < 5) && s.frameFrames < 600)
						break;
					if (frame.key || frame.modal)
						Camera::SetInputLocked(s.frameWasLocked);
					s.framePhase = 3;
					s.wait = frame.modal ? 0 : 3;	// The modal is drawn every frame it is up
					break;
				}

				// Behind a modal: the camera hasn't moved; then the modal closes (on its next frame) and the next case starts
				if (frame.modal)
				{
					if (!s.frameModalClose)
					{
						ViewportCamera::Rig rig;
						const bool hasRig = EditorCamera::GetRig(rig) && s.frameBefore;
						const double moved = hasRig ? std::hypot(rig.pivot.x - s.frameBefore->pivot.x, rig.pivot.y - s.frameBefore->pivot.y, rig.pivot.z - s.frameBefore->pivot.z) : 1e30;
						const double zoomed = hasRig ? std::abs(rig.distance - s.frameBefore->distance) : 1e30;
						EDITOR_INFO_TAG(LOG_TAG, "Framing {}: the pivot moved {:.3f} m, the distance {:.3f} m", frame.what, moved, zoomed);
						Check(s.frameModalOpen && moved < 1e-3 && zoomed < 1e-3, frame.what + ": the camera stays where it was");
						s.frameModalClose = true;
						break;
					}
					if (s.frameModalOpen)
						break;	// Closing
					++s.frameCase;
					s.framePhase = 0;
					break;
				}

				// Every corner of the framed box on the image as drawn, filling a good part of it, the camera on its center
				const ViewFraming::Box &box = s.frameBox;
				ViewportCamera::Rig rig;
				const bool hasRig = EditorCamera::GetRig(rig);
				const ViewFraming::Point center = box.GetCenter();
				const double offCenter = hasRig ? std::hypot(rig.pivot.x - center.x, rig.pivot.y - center.y, rig.pivot.z - center.z) : 1e30;
				int onImage = 0;
				float left = std::numeric_limits<float>::max(), top = left, right = -left, bottom = -left;
				for (int corner = 0; corner < 8; ++corner)
				{
					const Point3 point{ (corner & 1) ? box.max.x : box.min.x, (corner & 2) ? box.max.y : box.min.y, (corner & 4) ? box.max.z : box.min.z };
					ImVec2 screen;
					if (!view.WorldToScreen(point, screen))
						continue;
					left = std::min(left, screen.x);
					right = std::max(right, screen.x);
					top = std::min(top, screen.y);
					bottom = std::max(bottom, screen.y);
					const bool inside = screen.x >= view.imageMin.x - 2.0f && screen.x <= view.imageMin.x + view.imageSize.x + 2.0f &&
						screen.y >= view.imageMin.y - 2.0f && screen.y <= view.imageMin.y + view.imageSize.y + 2.0f;
					onImage += inside ? 1 : 0;
				}
				const double fill = onImage > 0 ? std::max((right - left) / std::max(1.0f, view.imageSize.x), (bottom - top) / std::max(1.0f, view.imageSize.y)) : 0.0;
				const ViewFraming::Point size = box.GetSize();
				const bool farthest = hasRig && rig.distance >= 4999.0;		// The camera's reach (5 km)
				const bool nearest = hasRig && rig.distance <= 2.0 + 1e-6;
				EDITOR_INFO_TAG(LOG_TAG, "Framing {}: {:.1f} x {:.1f} x {:.1f} m (measured in {:.2f} ms), camera {:.1f} m away, {} of 8 corners on the image, {:.0f}% of it",
					frame.what, size.x, size.y, size.z, s.frameMeasureMs, hasRig ? rig.distance : 0.0, onImage, fill * 100.0);
				Check(offCenter < 1e-3 * std::max(1.0, hasRig ? rig.distance : 1.0) + 1e-3, frame.what + ": the camera turns about its center");
				if (farthest)
					EDITOR_INFO_TAG(LOG_TAG, "Framing {}: wider than the camera can back off for, the fit isn't checked", frame.what);
				else
					Check(onImage == 8, frame.what + ": every corner of it is on the image");
				if (!farthest && !nearest)
					Check(fill > 0.5, frame.what + ": it fills the view (" + std::format("{:.0f}%", fill * 100.0) + ")");
				if (frame.node)
				{
					const double most = SelectionBounds::MINIMUM_SIZE + 1e-6;
					Check(size.x <= most && size.z <= most && s.frameShapeBox.IsValid() && s.frameShapeBox.GetRadius() > box.GetRadius(),
						frame.what + ": just the node is framed, not the whole pavement");
				}
				++s.frameCase;
				s.framePhase = 0;
				break;
			}

			case Step::LibraryFilters:
			{
				// A library-browser filter saved in the project: an undoable edit that marks the project changed
				ProjectFile::ProjectDocument *document = EditorProjects::GetDocument();
				s.step = Step::ItemMove;
				if (!document)
					break;
				const std::vector<ProjectFile::LibraryFilter> before = document->GetProject().libraryFilters;
				const uint64_t revision = document->GetRevision();
				ProjectFile::LibraryFilter filter;
				filter.name = "SelfTest Sidewalks";
				filter.search = "sidewalk";
				filter.types = { "fac", "lin" };
				std::vector<ProjectFile::LibraryFilter> saved = before;
				saved.push_back(filter);
				Check(EditorProjects::SetLibraryFilters(saved, "Save library filter SelfTest Sidewalks"), "library filters: saved in the open project");
				Check(document->GetProject().libraryFilters == saved && document->GetRevision() != revision && document->IsDirty(), "library filters: the project holds it and has unsaved changes");
				Check(EditorHistory::Undo() && document->GetProject().libraryFilters == before, "library filters: undo takes it back out");
				Check(EditorHistory::Redo() && document->GetProject().libraryFilters == saved, "library filters: redo puts it back");
				EditorHistory::Undo();
				s.step = Step::LargePolygonCreate;
				break;
			}

			case Step::LargePolygonCreate:
			{
				// A big draped polygon: a 300 m circle of 3000 nodes 700 m north of the scene's center
				s.step = Step::ItemMove;
				if (!EditorProjects::GetDocument())
					break;
				ProjectFile::SceneryItem item;
				item.kind = ProjectFile::ItemKind::Polygon;
				item.name = "SelfTest Large Polygon";
				item.resource = "lib/airport/ground/pavement/asphalt_L/plain.pol";
				std::vector<ProjectFile::GeoNode> ring;
				constexpr int NODES = 3000;
				for (int i = 0; i < NODES; ++i)
				{
					const double angle = 6.283185307179586 * i / NODES;
					ProjectFile::GeoNode node;
					projectProjection.ToGeo(XPlane::Point2{ 300.0 * std::sin(angle), -700.0 - 300.0 * std::cos(angle) }, node.latitude, node.longitude);
					ring.push_back(node);
				}
				item.rings.push_back(std::move(ring));
				s.largeVerticesBefore = GeometryBuffer::GetVertexCount();
				s.largeItem = EditorProjects::AddItem(item, context, "Add SelfTest Large Polygon");
				Check(!s.largeItem.empty(), "large polygon: a 3000 node polygon added to the project");
				s.largeEdits = 0;
				s.largeWorstFrame = 0.0f;
				s.wait = 60;
				s.step = s.largeItem.empty() ? Step::ItemMove : Step::LargePolygonSelect;
				break;
			}

			case Step::LargePolygonSelect:
			{
				s.largeVerticesAfterAdd = GeometryBuffer::GetVertexCount();
				EditorSelection::Select(context, Target::ForItem(s.largeItem));
				EditorTools::SetTool(EditorTools::Tool::Nodes);
				s.largeWorstFrame = 0.0f;
				s.wait = 20;
				s.step = Step::LargePolygonEdit;
				break;
			}

			case Step::LargePolygonEdit:
			{
				// Eight node moves a few frames apart, as quick clicks and drags would make; the slowest frame is kept
				s.largeWorstFrame = std::max(s.largeWorstFrame, ImGui::GetIO().DeltaTime);
				if (s.wait == 0 && s.largeEdits < 8)
				{
					const auto start = std::chrono::steady_clock::now();
					NodeTool::SelectNode(0, 0, static_cast<uint32_t>(s.largeEdits * 300), false);
					NodeTool::TranslateSelectedNodes(2.0, 1.0);
					EDITOR_INFO_TAG(LOG_TAG, "Large polygon edit {}: {:.1f} ms in the node tool", s.largeEdits + 1,
						std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
					++s.largeEdits;
					s.wait = 8;
					break;
				}
				if (s.largeEdits >= 8)
				{
					s.wait = 30;
					s.step = Step::LargePolygonCheck;
				}
				break;
			}

			case Step::LargePolygonCheck:
			{
				const uint32_t vertices = GeometryBuffer::GetVertexCount();
				const uint32_t added = s.largeVerticesAfterAdd > s.largeVerticesBefore ? s.largeVerticesAfterAdd - s.largeVerticesBefore : 0;
				const uint32_t grown = vertices > s.largeVerticesAfterAdd ? vertices - s.largeVerticesAfterAdd : 0;
				EDITOR_INFO_TAG(LOG_TAG, "Large polygon: slowest frame {:.1f} ms over 8 edits; geometry buffer {} -> {} (+{} for the polygon) -> {} vertices", s.largeWorstFrame * 1000.0f,
					s.largeVerticesBefore, s.largeVerticesAfterAdd, added, vertices);
				Check(s.largeWorstFrame < 0.25f, "large polygon: no frame over 250 ms while editing its nodes");
				Check(grown <= added + added / 2, "large polygon: edits reuse the scene's geometry space instead of piling it up");
				for (int i = 0; i < s.largeEdits; ++i)
					EditorHistory::Undo();
				EditorHistory::Undo();	// The add
				Check(FindItem(s.largeItem) == nullptr, "large polygon: undo takes the edits and the polygon back out");
				EditorTools::SetTool(EditorTools::Tool::Select);
				EditorSelection::Clear(context);
				s.wait = 30;
				s.step = Step::Thumbnails;
				break;
			}

			case Step::Thumbnails:
			{
				// One library asset of each kind that has a thumbnail
				s.step = Step::ItemMove;
				s.thumbnailFiles.clear();
				const std::shared_ptr<const XPlane::LibraryIndex> index = XPlane::LibraryManager::GetIndex();
				if (!index)
					break;
				for (const XPlane::AssetType type : { XPlane::AssetType::Object, XPlane::AssetType::Facade, XPlane::AssetType::Forest, XPlane::AssetType::Polygon,
					XPlane::AssetType::Line, XPlane::AssetType::String, XPlane::AssetType::AutogenPoint })
				{
					for (const XPlane::LibraryAsset &asset : index->GetAssets())
					{
						const XPlane::AssetProvider *resolved = asset.GetResolved();
						if (asset.type == type && resolved && resolved->fileExists && !asset.IsPrivate() && !asset.IsDeprecated())
						{
							s.thumbnailFiles.push_back(resolved->realPath);
							break;
						}
					}
				}
				if (s.thumbnailFiles.empty())
				{
					EDITOR_INFO_TAG(LOG_TAG, "No library assets: skipping the thumbnail tests");
					break;
				}
				s.thumbnailFrames = 0;
				s.step = Step::ThumbnailsWait;
				break;
			}

			case Step::ThumbnailsWait:
			{
				// Asked for every frame, as a panel showing them does (requests nobody draws are dropped)
				size_t ready = 0, failed = 0;
				std::string errors;
				for (const std::filesystem::path &file : s.thumbnailFiles)
				{
					AssetThumbnails::Thumbnail thumbnail;
					const AssetThumbnails::State state = AssetThumbnails::Get(file, thumbnail);
					ready += state == AssetThumbnails::State::Ready && thumbnail.texture != ImTextureID_Invalid ? 1 : 0;
					if (state == AssetThumbnails::State::Failed)
					{
						++failed;
						errors += "\n  " + VFS::ToUtf8(file.filename()) + ": " + AssetThumbnails::GetError(file);
					}
				}
				if (ready + failed < s.thumbnailFiles.size() && ++s.thumbnailFrames < 1200)
					break;

				const AssetThumbnails::Stats stats = AssetThumbnails::GetStats();
				size_t cached = 0;
				std::error_code ec;
				for (std::filesystem::directory_iterator it(VFS::GetAppLocation(VFS::AppLocation::Cache) / "thumbnails", ec), end; !ec && it != end; it.increment(ec))
					cached += it->path().extension() == ".png" ? 1 : 0;
				EDITOR_INFO_TAG(LOG_TAG, "Thumbnails: {} of {} drawn, {} failed, in {} frames ({} rendered in {:.0f} ms, {} from the disk cache, {} cached files){}", ready,
					s.thumbnailFiles.size(), failed, s.thumbnailFrames, stats.rendered, stats.renderMilliseconds, stats.fromDisk, cached, errors);
				Check(ready + failed == s.thumbnailFiles.size(), "thumbnails: every request finished");
				Check(ready + 1 >= s.thumbnailFiles.size(), "thumbnails: library objects, facades, forests, polygons, lines and strings are drawn");
				Check(cached >= ready, "thumbnails: kept in the disk cache");
				s.step = Step::ExtraView;
				break;
			}

			case Step::ExtraView:
			{
				// A second view drawn after the main one (VIEWPORT 2): a top view of the scene's center
				s.extraViewsBefore = Renderer::GetViewCount();
				s.extraView = Renderer::CreateView();
				Renderer::SetViewResolution(s.extraView, 320, 200);
				ImageResource *output = Renderer::GetViewOutput(s.extraView);
				Check(s.extraView != 0 && Renderer::GetViewCount() == s.extraViewsBefore + 1, "extra view: created");
				Check(output && output->GetWidth() == 320 && output->GetHeight() == 200, "extra view: its own 320 x 200 render targets");
				s.extraViewFrames = 0;
				s.step = Step::ExtraViewResize;
				break;
			}

			case Step::ExtraViewResize:
			case Step::ExtraViewCheck:
			{
				// Drawn every frame its camera is set; resized once halfway
				Renderer::ViewCamera camera;
				camera.position = Vec3(0.0f, 600.0f, 0.0f);
				camera.pitch = -1.5707f;
				camera.orthographic = true;
				camera.orthographicHeight = 800.0f;
				Renderer::SetViewCamera(s.extraView, camera);
				if (++s.extraViewFrames < 30)
					break;
				if (s.step == Step::ExtraViewResize)
				{
					Renderer::SetViewResolution(s.extraView, 400, 300);
					ImageResource *output = Renderer::GetViewOutput(s.extraView);
					Check(output && output->GetWidth() == 400 && output->GetHeight() == 300, "extra view: resized to 400 x 300");
					s.extraViewFrames = 0;
					s.step = Step::ExtraViewCheck;
					break;
				}
				const ImageResource *output = Renderer::GetViewOutput(s.extraView);
				Check(output && output->GetLayout(0) == Layout::ImageLayout::ShaderRead, "extra view: its output drawn and ready to show");
				const ImageResource *main = Renderer::GetRenderTarget(Renderer_RenderTarget::frame_output);
				Check(main && main != output && main->GetWidth() != 400, "extra view: the main view kept its own targets");
				Renderer::DestroyView(s.extraView);
				Check(Renderer::GetViewOutput(s.extraView) == nullptr && Renderer::GetViewCount() == s.extraViewsBefore, "extra view: destroyed with its targets");
				s.extraView = 0;
				s.step = Step::ItemMove;
				break;
			}

			case Step::ItemMove:
			{
				s.itemId = FindProjectItem(ProjectFile::ItemKind::Polygon, false);
				if (s.itemId.empty())
					s.itemId = FindProjectItem(ProjectFile::ItemKind::Line, false);
				ProjectFile::SceneryItem *item = FindItem(s.itemId);
				if (!item)
				{
					EDITOR_INFO_TAG(LOG_TAG, "No project polygon or line: skipping the item tests");
					s.step = Step::ObjectMove;
					break;
				}
				s.itemBefore = *item;
				EditorSelection::Select(context, Target::ForItem(s.itemId));
				const bool moved = TransformTool::TransformSelection(10.0, 0.0, 0.0, 1.0);
				item = FindItem(s.itemId);
				Check(moved && item, "move a project shape 10 m east");
				if (item)
				{
					s.itemAfter = *item;
					const double expected = 10.0 / projectProjection.GetMetersPerDegreeLongitude();
					const ProjectFile::GeoNode &before = s.itemBefore->rings[0][0];
					const ProjectFile::GeoNode &after = item->rings[0][0];
					Check(std::abs(after.longitude - before.longitude - expected) < 1e-9 && std::abs(after.latitude - before.latitude) < 1e-9,
						"its nodes moved 10 m east and nothing north (lon +" + std::to_string(after.longitude - before.longitude) + ")");
				}
				s.wait = 5;
				s.step = Step::ItemUndo;
				break;
			}

			case Step::ItemUndo:
			{
				EditorHistory::Undo();
				const ProjectFile::SceneryItem *item = FindItem(s.itemId);
				Check(item && SameItem(*item, *s.itemBefore), "undo puts the project shape back bit for bit");
				s.wait = 5;
				s.step = Step::ItemRedo;
				break;
			}

			case Step::ItemRedo:
			{
				EditorHistory::Redo();
				const ProjectFile::SceneryItem *item = FindItem(s.itemId);
				Check(item && SameItem(*item, *s.itemAfter), "redo moves it again");
				EditorHistory::Undo();
				s.wait = 5;
				s.step = Step::ItemRotate;
				break;
			}

			case Step::ItemRotate:
			{
				const bool turned = TransformTool::TransformSelection(0.0, 0.0, 90.0, 1.0);
				const ProjectFile::SceneryItem *item = FindItem(s.itemId);
				Check(turned && item && item->rings != s.itemBefore->rings, "turn the project shape 90 degrees about its center");
				if (item && item->kind == ProjectFile::ItemKind::Polygon)
					Check(std::abs(std::remainder(static_cast<double>(item->textureHeading) - s.itemBefore->textureHeading + 90.0, 360.0)) < 1e-3, "its texture heading turned with it");
				s.wait = 5;
				s.step = Step::ItemRotateUndo;
				break;
			}

			case Step::ItemRotateUndo:
			{
				EditorHistory::Undo();
				const ProjectFile::SceneryItem *item = FindItem(s.itemId);
				Check(item && SameItem(*item, *s.itemBefore), "undo of the turn restores it bit for bit");
				s.wait = 5;
				s.step = Step::ObjectMove;
				break;
			}

			case Step::ObjectMove:
			{
				s.objectId = FindProjectItem(ProjectFile::ItemKind::Object, true);
				ProjectFile::SceneryItem *item = FindItem(s.objectId);
				if (!item)
				{
					EDITOR_INFO_TAG(LOG_TAG, "No placed project object: skipping the object tests");
					s.step = Step::RowMove;
					break;
				}
				s.objectBefore = *item;
				EditorSelection::Select(context, Target::ForItem(s.objectId));
				const bool moved = TransformTool::TransformSelection(5.0, 5.0, 30.0, 1.0);
				item = FindItem(s.objectId);
				Check(moved && item, "move and turn a project object");
				if (item)
				{
					const XPlane::Point2 a = projectProjection.ToLocal(s.objectBefore->latitude, s.objectBefore->longitude);
					const XPlane::Point2 b = projectProjection.ToLocal(item->latitude, item->longitude);
					Check(std::abs(b.x - a.x - 5.0) < 0.02 && std::abs(-(b.z - a.z) - 5.0) < 0.02, "the object moved 5 m east and 5 m north (" + std::to_string(b.x - a.x) + ", " + std::to_string(a.z - b.z) + ")");
					Check(std::abs(std::remainder(static_cast<double>(item->heading) - s.objectBefore->heading + 30.0, 360.0)) < 0.05, "its heading turned 30 degrees (clockwise heading -30)");
				}
				s.wait = 3;
				s.step = Step::ObjectUndo;
				break;
			}

			case Step::ObjectUndo:
			{
				EditorHistory::Undo();
				const ProjectFile::SceneryItem *item = FindItem(s.objectId);
				const bool back = item && std::abs(item->latitude - s.objectBefore->latitude) < 1e-7 && std::abs(item->longitude - s.objectBefore->longitude) < 1e-7 &&
					std::abs(std::remainder(static_cast<double>(item->heading) - s.objectBefore->heading, 360.0)) < 0.01;
				Check(back, "undo puts the object back (within the scene's float precision)");
				s.wait = 3;
				s.step = Step::RowMove;
				break;
			}

			case Step::RowMove:
			{
				XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				s.pavement = ~0u;
				if (airport)
				{
					for (uint32_t i = 0; i < airport->airport.pavements.size(); ++i)
					{
						if (!airport->airport.pavements[i].rings.empty() && airport->airport.pavements[i].rings[0].nodes.size() >= 4)
						{
							s.pavement = i;
							break;
						}
					}
				}
				if (s.pavement == ~0u)
				{
					EDITOR_INFO_TAG(LOG_TAG, "No airport pavement: skipping the airport row tests");
					s.step = Step::GizmoBegin;
					break;
				}
				s.rowBefore = AirportEdit::Capture(airport->airport, AirportElementKind::Pavement, s.pavement);
				EditorSelection::Select(context, Target::ForElement(AirportElementKind::Pavement, s.pavement));
				const bool moved = TransformTool::TransformSelection(4.0, 0.0, 0.0, 1.0);
				const XPlane::AptNode &before = PavementRings(s.rowBefore)->front().nodes.front();
				const XPlane::AptNode &after = airport->airport.pavements[s.pavement].rings.front().nodes.front();
				const double expected = 4.0 / XPlane::SceneAirports::GetProjection().GetMetersPerDegreeLongitude();
				Check(moved && std::abs(after.longitude - before.longitude - expected) < 1e-9, "move an airport pavement 4 m east");
				s.wait = 4;	// The row is rebuilt on the next Tick (the log has its time)
				s.step = Step::RowUndo;
				break;
			}

			case Step::RowUndo:
			{
				std::vector<uint64_t> parts;
				XPlane::SceneAirports::FindEntities(AirportElementKind::Pavement, s.pavement, parts);
				Check(!parts.empty(), "the moved row was rebuilt (" + std::to_string(parts.size()) + " part entities)");
				EditorHistory::Undo();
				XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				Check(airport && SameChains(airport->airport.pavements[s.pavement].rings, *PavementRings(s.rowBefore)), "undo puts the pavement back bit for bit");
				s.wait = 4;
				s.step = Step::GizmoBegin;
				break;
			}

			// The gizmo, dragged with a scripted mouse: hover a handle, press, drag, release, then check what moved
			// against the cursor's path (worked out from the camera alone), and undo it
			case Step::GizmoBegin:
			{
				TransformTool::Settings &settings = TransformTool::GetSettings();
				s.snapBefore = settings.snap;
				s.localBefore = settings.localSpace;
				settings.snap = false;			// Exact amounts (Ctrl stays up)
				settings.localSpace = false;	// World axes: X east
				ViewportCamera::Rig rig;
				if (EditorCamera::GetRig(rig))
					s.gizmoRig = rig;
				s.gizmoObject = FindProjectItem(ProjectFile::ItemKind::Object, true);
				s.gizmoShape = FindProjectItem(ProjectFile::ItemKind::Polygon, false);
				s.gizmoPavement = ~0u;
				if (const XPlane::AirportDocument *airport = EditorAirports::GetDocument())
				{
					for (uint32_t i = 0; i < airport->airport.pavements.size() && s.gizmoPavement == ~0u; ++i)
						if (!airport->airport.pavements[i].rings.empty() && airport->airport.pavements[i].rings[0].nodes.size() >= 4)
							s.gizmoPavement = i;
				}
				EDITOR_INFO_TAG(LOG_TAG, "Gizmo checks: object '{}', polygon '{}', pavement {}", s.gizmoObject, s.gizmoShape, static_cast<int>(s.gizmoPavement));
				s.step = Step::GizmoObjectSelect;
				break;
			}

			case Step::GizmoObjectSelect:
			{
				const ProjectFile::SceneryItem *item = FindItem(s.gizmoObject);
				if (!item)
				{
					EDITOR_INFO_TAG(LOG_TAG, "No placed project object: skipping the object gizmo checks");
					s.step = Step::GizmoShapeSelect;
					break;
				}
				s.gizmoBefore = *item;
				EditorSelection::Select(context, Target::ForItem(s.gizmoObject));
				EditorTools::SetTool(EditorTools::Tool::Move);
				EditorTools::FrameSelection();
				s.wait = 60;	// The camera settles on it
				s.step = Step::GizmoObjectMove;
				break;
			}

			case Step::GizmoObjectMove:
			case Step::GizmoObjectCancel:
			{
				// The X arrow, dragged 80 pixels further out along its line (Esc halfway, the second time)
				const bool cancel = s.step == Step::GizmoObjectCancel;
				ImVec2 grip, center;
				ViewportGizmo::Frame frame;
				const bool shown = ViewportGizmo::GetHandleScreen(ViewportGizmo::AxisX, grip) && ViewportGizmo::GetFrame(frame) && view.WorldToScreen(frame.pivot, center);
				if (!cancel)
					Check(shown && ViewportGizmo::GetHandleScreen(ViewportGizmo::Center, center), "the Move tool shows a gizmo with an X arrow and a center on '" + s.gizmoBefore->name + "'");
				if (!shown)
				{
					s.step = Step::GizmoShapeSelect;
					break;
				}
				const ImVec2 direction = ScreenDirection(center, grip);
				ImVec2 to = ScreenAdd(grip, direction, 80.0f);
				if (!view.Contains(to))
					to = ScreenAdd(grip, direction, -40.0f);
				// Whole pixels, off the axis' line by less than one: the drag projects onto the axis, the check does too
				grip = Pixel(grip);
				to = Pixel(to);
				const std::optional<double> a = AlongAxis(view, frame.pivot, frame.axes[0], grip);
				const std::optional<double> b = AlongAxis(view, frame.pivot, frame.axes[0], to);
				s.expected = a && b ? *b - *a : 1e30;
				StartDrag(s, ViewportGizmo::AxisX, grip, ScreenAdd(grip, ScreenAdd(to, grip, -1.0f), 0.5f), to,
					cancel ? Step::GizmoObjectCancelCheck : Step::GizmoObjectMoveCheck, cancel);
				break;
			}

			case Step::GizmoObjectMoveCheck:
			{
				const ProjectFile::SceneryItem *item = FindItem(s.gizmoObject);
				Check(EditorHistory::GetRevision() != s.historyBefore, "releasing the drag makes an undo step");
				if (item)
				{
					const XPlane::Point2 before = ItemLocal(*s.gizmoBefore), after = ItemLocal(*item);
					const double east = after.x - before.x, north = before.z - after.z;
					Check(std::abs(east - s.expected) < std::max(0.03, std::abs(s.expected) * 0.02) && std::abs(north) < 0.03,
						std::format("dragging the X arrow moved the object {:.3f} m east (the cursor's path says {:.3f}) and {:.3f} m north", east, s.expected, north));
				}
				EditorHistory::Undo();
				item = FindItem(s.gizmoObject);
				Check(item && std::abs(item->latitude - s.gizmoBefore->latitude) < 1e-7 && std::abs(item->longitude - s.gizmoBefore->longitude) < 1e-7, "undo puts the dragged object back");
				s.wait = 3;
				s.step = Step::GizmoObjectCancel;
				break;
			}

			case Step::GizmoObjectCancelCheck:
			{
				const ProjectFile::SceneryItem *item = FindItem(s.gizmoObject);
				Check(EditorHistory::GetRevision() == s.historyBefore && item && std::abs(item->latitude - s.gizmoBefore->latitude) < 1e-7 &&
					std::abs(item->longitude - s.gizmoBefore->longitude) < 1e-7, "Esc halfway through a drag leaves the object where it was, with no undo step");
				EditorTools::SetTool(EditorTools::Tool::Rotate);
				s.wait = 3;
				s.step = Step::GizmoObjectRotate;
				break;
			}

			case Step::GizmoObjectRotate:
			{
				// The Y ring (an object only turns about the vertical), grabbed nearest the camera and swept 35 degrees on screen
				ImVec2 grip, center;
				ViewportGizmo::Frame frame;
				const bool shown = ViewportGizmo::GetHandleScreen(ViewportGizmo::AxisY, grip) && ViewportGizmo::GetFrame(frame) && view.WorldToScreen(frame.pivot, center);
				ImVec2 unused;
				Check(shown && !ViewportGizmo::GetHandleScreen(ViewportGizmo::AxisX, unused) && !ViewportGizmo::GetHandleScreen(ViewportGizmo::ViewRing, unused),
					"the Rotate tool shows only the Y ring on an X-Plane object (it has a heading only)");
				if (!shown || !SeesGround(view, frame.pivot))
				{
					EDITOR_INFO_TAG(LOG_TAG, "The ring isn't shown or is seen edge-on: skipping the drag");
					s.step = Step::GizmoShapeSelect;
					break;
				}
				constexpr double SWEEP = -35.0 / 57.29577951308232;
				const ImVec2 to = Pixel(ScreenTurn(grip, center, SWEEP));
				grip = Pixel(grip);
				const std::optional<double> swept = SweptOnGround(view, frame.pivot, grip, to);
				s.expected = swept ? *swept * 57.29577951308232 : 1e30;
				StartDrag(s, ViewportGizmo::AxisY, grip, Pixel(ScreenTurn(grip, center, SWEEP * 0.5)), to, Step::GizmoObjectRotateCheck);
				break;
			}

			case Step::GizmoObjectRotateCheck:
			{
				const ProjectFile::SceneryItem *item = FindItem(s.gizmoObject);
				if (item)
				{
					// Headings run clockwise: a counter-clockwise turn lowers them
					const double turned = std::remainder(static_cast<double>(item->heading) - s.gizmoBefore->heading, 360.0);
					const XPlane::Point2 before = ItemLocal(*s.gizmoBefore), after = ItemLocal(*item);
					Check(std::abs(turned + s.expected) < 0.3 && std::hypot(after.x - before.x, after.z - before.z) < 0.03,
						std::format("dragging the Y ring turned the object's heading by {:.2f} deg (the cursor swept {:.2f} counter-clockwise) about its own pivot", turned, s.expected));
				}
				EditorHistory::Undo();
				item = FindItem(s.gizmoObject);
				Check(item && std::abs(std::remainder(static_cast<double>(item->heading) - s.gizmoBefore->heading, 360.0)) < 0.01, "undo turns it back");
				s.wait = 3;
				s.step = Step::GizmoShapeSelect;
				break;
			}

			case Step::GizmoShapeSelect:
			{
				const ProjectFile::SceneryItem *item = FindItem(s.gizmoShape);
				if (!item)
				{
					EDITOR_INFO_TAG(LOG_TAG, "No project polygon: skipping the scale gizmo check");
					s.step = Step::GizmoNodesSelect;
					break;
				}
				s.gizmoBefore = *item;
				EditorSelection::Select(context, Target::ForItem(s.gizmoShape));
				EditorTools::SetTool(EditorTools::Tool::Scale);
				EditorTools::FrameSelection();
				s.wait = 60;
				s.step = Step::GizmoShapeScale;
				break;
			}

			case Step::GizmoShapeScale:
			{
				// The X box, dragged to half as far again from the center: x1.5 along X
				ImVec2 grip, center;
				ViewportGizmo::Frame frame;
				const bool shown = ViewportGizmo::GetHandleScreen(ViewportGizmo::AxisX, grip) && ViewportGizmo::GetFrame(frame) && view.WorldToScreen(frame.pivot, center);
				Check(shown, "the Scale tool shows a gizmo with an X box on the polygon");
				if (!shown)
				{
					s.step = Step::GizmoNodesSelect;
					break;
				}
				// The gizmo scales by how far along the axis' screen direction the cursor is, against where it pressed
				const ImVec2 out = ScreenAdd(grip, center, -1.0f);
				const ImVec2 direction = ScreenDirection(center, grip);
				const ImVec2 from = Pixel(grip), to = Pixel(ScreenAdd(center, out, 1.5f));
				const auto along = [&](const ImVec2 &p) { return static_cast<double>((p.x - center.x) * direction.x + (p.y - center.y) * direction.y); };
				s.expected = along(to) / along(from);
				StartDrag(s, ViewportGizmo::AxisX, from, Pixel(ScreenAdd(center, out, 1.25f)), to, Step::GizmoShapeScaleCheck);
				break;
			}

			case Step::GizmoShapeScaleCheck:
			{
				const ProjectFile::SceneryItem *item = FindItem(s.gizmoShape);
				if (item)
				{
					const auto [width0, depth0] = ItemExtent(*s.gizmoBefore);
					const auto [width1, depth1] = ItemExtent(*item);
					const double ratioX = width1 / std::max(1e-9, width0), ratioZ = depth1 / std::max(1e-9, depth0);
					Check(std::abs(ratioX - s.expected) < 0.01 && std::abs(ratioZ - 1.0) < 0.002,
						std::format("dragging the X box scaled the polygon x{:.4f} east-west (expected x{:.2f}) and x{:.4f} north-south", ratioX, s.expected, ratioZ));
				}
				EditorHistory::Undo();
				item = FindItem(s.gizmoShape);
				Check(item && SameItem(*item, *s.gizmoBefore), "undo of the scale restores the polygon bit for bit");
				s.wait = 3;
				s.step = Step::GizmoNodesSelect;
				break;
			}

			case Step::GizmoNodesSelect:
			{
				XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				if (!airport || s.gizmoPavement == ~0u)
				{
					EDITOR_INFO_TAG(LOG_TAG, "No airport pavement: skipping the node gizmo checks");
					s.step = Step::GizmoEnd;
					break;
				}
				s.gizmoRow = AirportEdit::Capture(airport->airport, AirportElementKind::Pavement, s.gizmoPavement);
				EditorTools::SetTool(EditorTools::Tool::Nodes);
				EditorSelection::Select(context, Target::ForElement(AirportElementKind::Pavement, s.gizmoPavement));
				s.wait = 2;	// The node tool opens its sessions on the next frames
				s.step = Step::GizmoNodesPick;
				break;
			}

			case Step::GizmoNodesPick:
			{
				// Two nodes picked with the node tool, then W: the gizmo goes on them, not on the pavement
				const bool picked = NodeTool::SelectNode(0, 0, 0, false) && NodeTool::SelectNode(0, 0, 1, true);
				EditorTools::SetTool(EditorTools::Tool::Move);
				Check(picked && NodeTool::HasNodeSelection() && NodeTool::GetSelectedNodeCount() == 2, "nodes picked with V stay picked when switching to Move (W)");
				EditorTools::FrameSelection();
				s.wait = 60;
				s.step = Step::GizmoNodesMove;
				break;
			}

			case Step::GizmoNodesMove:
			{
				ImVec2 grip, center;
				ViewportGizmo::Frame frame;
				const bool shown = ViewportGizmo::GetHandleScreen(ViewportGizmo::AxisX, grip) && ViewportGizmo::GetFrame(frame) && view.WorldToScreen(frame.pivot, center);
				const XPlane::Point2 a = SnapshotNode(s.gizmoRow, 0), b = SnapshotNode(s.gizmoRow, 1);
				Check(shown && std::hypot(frame.pivot.x - (a.x + b.x) * 0.5, frame.pivot.z - (a.z + b.z) * 0.5) < 0.01, "the Move gizmo sits between the two picked nodes");
				if (!shown)
				{
					s.step = Step::GizmoEnd;
					break;
				}
				const ImVec2 direction = ScreenDirection(center, grip);
				ImVec2 to = ScreenAdd(grip, direction, 60.0f);
				if (!view.Contains(to))
					to = ScreenAdd(grip, direction, -30.0f);
				grip = Pixel(grip);
				to = Pixel(to);
				const std::optional<double> from = AlongAxis(view, frame.pivot, frame.axes[0], grip);
				const std::optional<double> until = AlongAxis(view, frame.pivot, frame.axes[0], to);
				s.expected = from && until ? *until - *from : 1e30;
				StartDrag(s, ViewportGizmo::AxisX, grip, ScreenAdd(grip, ScreenAdd(to, grip, -1.0f), 0.5f), to, Step::GizmoNodesMoveCheck);
				break;
			}

			case Step::GizmoNodesMoveCheck:
			{
				// Every apt.dat row after the edit is a row from before, either where it was or moved by the drag (rows are
				// matched by position: writing the ring back may order or group them differently)
				const std::vector<XPlane::AptNodeChain> *rings = PavementRings(s.gizmoRow);
				const XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				std::vector<XPlane::Point2> before, after;
				if (rings && !rings->empty())
					for (uint32_t n = 0; n < rings->front().nodes.size(); ++n)
						before.push_back(SnapshotNode(s.gizmoRow, n));
				if (airport && s.gizmoPavement < airport->airport.pavements.size() && !airport->airport.pavements[s.gizmoPavement].rings.empty())
					for (uint32_t n = 0; n < airport->airport.pavements[s.gizmoPavement].rings[0].nodes.size(); ++n)
						after.push_back(PavementNode(s.gizmoPavement, n));
				const double tolerance = std::max(0.03, std::abs(s.expected) * 0.02);
				uint32_t moved = 0, kept = 0, unexplained = 0;
				for (const XPlane::Point2 &p : after)
				{
					const auto movedBy = [&](const double dx) { return std::ranges::any_of(before, [&](const XPlane::Point2 &b) { return std::abs(p.x - b.x - dx) < (dx == 0.0 ? 1e-6 : tolerance) && std::abs(p.z - b.z) < (dx == 0.0 ? 1e-6 : 0.03); }); };
					if (movedBy(0.0))
						++kept;
					else if (movedBy(s.expected))
						++moved;
					else
						++unexplained;
				}
				Check(moved >= 2 && kept >= 1 && unexplained == 0, std::format("dragging the X arrow moved the picked nodes {:.3f} m east ({} rows) and left the rest where they were ({} rows, {} rows unexplained)",
					s.expected, moved, kept, unexplained));
				EditorHistory::Undo();
				airport = EditorAirports::GetDocument();
				Check(airport && SameChains(airport->airport.pavements[s.gizmoPavement].rings, *PavementRings(s.gizmoRow)), "undo of the node move restores the pavement bit for bit");
				EditorTools::SetTool(EditorTools::Tool::Rotate);
				s.wait = 3;
				s.step = Step::GizmoNodesRotate;
				break;
			}

			case Step::GizmoNodesRotate:
			{
				ImVec2 grip, center;
				ViewportGizmo::Frame frame;
				const bool shown = NodeTool::GetSelectedNodeCount() == 2 && ViewportGizmo::GetHandleScreen(ViewportGizmo::AxisY, grip) && ViewportGizmo::GetFrame(frame) &&
					view.WorldToScreen(frame.pivot, center);
				Check(shown, "the Rotate tool (E) shows the Y ring on the picked nodes");
				if (!shown || !SeesGround(view, frame.pivot))
				{
					s.step = Step::GizmoEnd;
					break;
				}
				constexpr double SWEEP = 40.0 / 57.29577951308232;
				const ImVec2 to = Pixel(ScreenTurn(grip, center, SWEEP));
				grip = Pixel(grip);
				const std::optional<double> swept = SweptOnGround(view, frame.pivot, grip, to);
				s.expected = swept ? *swept * 57.29577951308232 : 1e30;
				StartDrag(s, ViewportGizmo::AxisY, grip, Pixel(ScreenTurn(grip, center, SWEEP * 0.5)), to, Step::GizmoNodesRotateCheck);
				break;
			}

			case Step::GizmoNodesRotateCheck:
			{
				const XPlane::Point2 a0 = SnapshotNode(s.gizmoRow, 0), b0 = SnapshotNode(s.gizmoRow, 1);
				const XPlane::Point2 a1 = PavementNode(s.gizmoPavement, 0), b1 = PavementNode(s.gizmoPavement, 1);
				const double vx0 = b0.x - a0.x, vz0 = b0.z - a0.z, vx1 = b1.x - a1.x, vz1 = b1.z - a1.z;
				const double turned = std::atan2(vz0 * vx1 - vx0 * vz1, vx0 * vx1 + vz0 * vz1) * 57.29577951308232;
				Check(std::abs(std::hypot(vx1, vz1) - std::hypot(vx0, vz0)) < 0.02 && std::abs(turned - s.expected) < 0.3,
					std::format("dragging the Y ring turned the two nodes {:.2f} deg about their center (the cursor swept {:.2f}), keeping their distance", turned, s.expected));
				EditorHistory::Undo();
				XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				Check(airport && SameChains(airport->airport.pavements[s.gizmoPavement].rings, *PavementRings(s.gizmoRow)), "undo of the node turn restores the pavement bit for bit");
				s.wait = 3;
				s.step = Step::GizmoEnd;
				break;
			}

			case Step::GizmoEnd:
			{
				NodeTool::ClearNodeSelection();
				EditorTools::SetTool(EditorTools::Tool::Select);
				TransformTool::Settings &settings = TransformTool::GetSettings();
				settings.snap = s.snapBefore;
				settings.localSpace = s.localBefore;
				if (s.gizmoRig)
					EditorCamera::SetRig(*s.gizmoRig);
				s.wait = 10;
				s.step = s.gizmoOnly ? Step::Finish : (s.pavement == ~0u ? Step::Delete : Step::NodeSelect);
				break;
			}

			case Step::GizmoDrag:
			{
				// One phase a frame: what is queued now reaches the tools on the next frame
				switch (s.dragPhase++)
				{
					case 0:
						UI::SetScriptedMouse(s.dragFrom, false);
						break;
					case 1:
					{
						const bool hovered = ViewportGizmo::GetHovered() == s.dragHandle;
						if (!hovered && !s.dragRetried)
						{
							// Real input reaching the window (a key, a button) can get in the way once: look again shortly
							const ImGuiIO &io = ImGui::GetIO();
							ImVec2 now(-1.0f, -1.0f);
							const bool shown = ViewportGizmo::GetHandleScreen(s.dragHandle, now);
							EDITOR_WARN_TAG(LOG_TAG, "The handle isn't hovered: mouse ({:.0f}, {:.0f}), handle {} at ({:.0f}, {:.0f}), hovered {}, Alt {}, right {}, middle {}: trying again",
								io.MousePos.x, io.MousePos.y, shown ? "shown" : "not shown", now.x, now.y, static_cast<int>(ViewportGizmo::GetHovered()), io.KeyAlt,
								ImGui::IsMouseDown(ImGuiMouseButton_Right), ImGui::IsMouseDown(ImGuiMouseButton_Middle));
							s.dragRetried = true;
							s.dragPhase = 1;
							s.wait = 10;
							break;
						}
						Check(hovered, "the handle under the cursor lights up (hovered)");
						UI::SetScriptedMouse(s.dragFrom, true);
						break;
					}
					case 2:
						Check(ViewportGizmo::IsActive() && ViewportGizmo::GetHovered() == s.dragHandle, "pressing on it starts a drag on that handle");
						UI::SetScriptedMouse(s.dragMid, true);
						break;
					case 3:
						if (s.dragHold)
						{
							// Showcase: held halfway until the hold ends (Escape, then let go)
							--s.dragPhase;
							if (--s.holdFrames > 0)
								break;
							EditorTools::Escape(context);
							s.dragPhase = 4;
							UI::SetScriptedMouse(s.dragMid, false);
							break;
						}
						if (s.dragCancel)
						{
							EditorTools::Escape(context);
							Check(!ViewportGizmo::IsActive() && !TransformTool::IsUsing(), "Esc ends the drag");
						}
						UI::SetScriptedMouse(s.dragTo, true);
						break;
					case 4:
						UI::SetScriptedMouse(s.dragHold ? s.dragMid : s.dragTo, false);
						break;
					default:
						UI::SetScriptedMouse(std::nullopt);
						s.wait = 3;	// Edited rows / items are rebuilt
						s.step = s.dragNext;
						break;
				}
				break;
			}

			case Step::NodeSelect:
				EditorTools::SetTool(EditorTools::Tool::Nodes);
				EditorSelection::Select(context, Target::ForElement(AirportElementKind::Pavement, s.pavement));
				s.wait = 2;	// The node tool opens its sessions on the next frames
				s.step = Step::NodeMove;
				break;

			case Step::NodeMove:
			{
				Check(NodeTool::HasShapes(), "the node tool opens the selected pavement");
				NodeTool::SelectAllNodes();
				const size_t nodes = NodeTool::GetSelectedNodeCount();
				const bool moved = NodeTool::TranslateSelectedNodes(0.0, 3.0);
				XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				const XPlane::AptNode &before = PavementRings(s.rowBefore)->front().nodes.front();
				const XPlane::AptNode &after = airport->airport.pavements[s.pavement].rings.front().nodes.front();
				const double expected = 3.0 / XPlane::SceneAirports::GetProjection().GetMetersPerDegreeLatitude();
				Check(moved && nodes > 0 && std::abs(after.latitude - before.latitude - expected) < 1e-9, "move all " + std::to_string(nodes) + " nodes of the pavement 3 m north");
				s.wait = 4;
				s.step = Step::NodeUndo;
				break;
			}

			case Step::NodeUndo:
			{
				EditorHistory::Undo();
				XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				Check(airport && SameChains(airport->airport.pavements[s.pavement].rings, *PavementRings(s.rowBefore)), "undo of the node edit restores the pavement bit for bit");
				s.wait = 4;
				s.step = Step::NodeTypes;
				break;
			}

			case Step::NodeTypes:
			{
				NodeTool::SelectAllNodes();
				const bool set = NodeTool::SetSelectedNodeType(Splines::NodeType::Smooth);
				XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				Check(set && airport && !SameChains(airport->airport.pavements[s.pavement].rings, *PavementRings(s.rowBefore)), "make every pavement node smooth");
				s.wait = 4;
				s.step = Step::NodeTypesCheck;
				break;
			}

			case Step::NodeTypesCheck:
			{
				// Read back from the rewritten rows: smooth nodes are split pairs whose handles line up, or mirror images
				Splines::NodeType type = Splines::NodeType::Corner;
				const bool same = NodeTool::GetSelectedNodeType(type);
				Check(NodeTool::GetSelectedNodeCount() > 0 && same && type == Splines::NodeType::Smooth,
					std::string("the nodes read back as smooth after the rows were rewritten (") + (same ? Splines::GetNodeTypeName(type) : "mixed") + ")");
				EditorHistory::Undo();
				XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				Check(airport && SameChains(airport->airport.pavements[s.pavement].rings, *PavementRings(s.rowBefore)), "undo of the node types restores the pavement bit for bit");
				s.wait = 4;
				s.step = Step::BSpline;
				break;
			}

			case Step::BSpline:
			{
				NodeTool::SelectAllNodes();
				const bool made = NodeTool::SetBSpline(true);
				Check(made && NodeTool::IsBSplineActive(), "edit the pavement as a B-spline");
				s.wait = 4;
				s.step = Step::BSplineMove;
				break;
			}

			case Step::BSplineMove:
			{
				// apt.dat stores bezier nodes only: the B-spline must be recognized again in the rewritten rows
				Check(NodeTool::IsBSplineActive(), "the rewritten pavement is recognized as a B-spline again");
				NodeTool::SelectAllNodes();
				const bool moved = NodeTool::TranslateSelectedNodes(0.0, 2.0);
				Check(moved, "move all of its control points 2 m north");
				s.wait = 4;
				s.step = Step::BSplineCheck;
				break;
			}

			case Step::BSplineCheck:
			{
				Check(NodeTool::IsBSplineActive(), "still a B-spline after its control points moved");
				EditorHistory::Undo();
				EditorHistory::Undo();
				s.wait = 4;
				s.step = Step::BSplineUndoCheck;
				break;
			}

			case Step::BSplineUndoCheck:
			{
				XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				Check(airport && SameChains(airport->airport.pavements[s.pavement].rings, *PavementRings(s.rowBefore)), "undoing the B-spline restores the pavement bit for bit");
				NodeTool::SelectAllNodes();
				Check(!NodeTool::IsBSplineActive(), "the restored pavement is edited with nodes and handles again");
				s.wait = 2;
				s.step = Step::LineClose;
				break;
			}

			case Step::LineClose:
			{
				// A line or string that can close (three nodes or more) or open; a two-node one must refuse
				std::string shortLine;
				s.lineId.clear();
				if (ProjectFile::ProjectDocument *document = EditorProjects::GetDocument())
				{
					document->GetProject().ForEachItem([&](const ProjectFile::SceneryItem &item, int)
					{
						using ProjectFile::ItemKind;
						if ((item.kind != ItemKind::Line && item.kind != ItemKind::String) || item.locked || item.rings.size() != 1)
							return true;
						if (item.closed || item.rings[0].size() >= 3)
						{
							s.lineId = item.id;
							return false;
						}
						if (shortLine.empty())
							shortLine = item.id;
						return true;
					});
				}
				if (s.lineId.empty() && !shortLine.empty())
				{
					EditorSelection::Select(context, Target::ForItem(shortLine));
					NodeTool::ClearNodeSelection();
					const ProjectFile::SceneryItem before = *FindItem(shortLine);
					const bool refused = !NodeTool::CanToggleClosed() && !NodeTool::ToggleClosed();
					Check(refused && SameItem(*FindItem(shortLine), before), "a two-node line refuses to close and stays as it was");
				}
				ProjectFile::SceneryItem *item = FindItem(s.lineId);
				if (!item)
				{
					EDITOR_INFO_TAG(LOG_TAG, "No project line or string of three nodes: skipping the close / open test");
					EditorTools::SetTool(EditorTools::Tool::Select);
					s.step = Step::Delete;
					break;
				}
				s.lineBefore = *item;
				EditorSelection::Select(context, Target::ForItem(s.lineId));
				NodeTool::ClearNodeSelection();
				bool closed = false;
				const bool can = NodeTool::CanToggleClosed(&closed);
				const bool toggled = can && NodeTool::ToggleClosed();
				item = FindItem(s.lineId);
				const size_t nodesBefore = s.lineBefore->rings[0].size();
				const size_t nodesAfter = item && !item->rings.empty() ? item->rings[0].size() : 0;
				Check(toggled && item && item->closed != s.lineBefore->closed && nodesAfter == nodesBefore + (closed ? 1 : 0),
					std::string(closed ? "open" : "close") + " a project line (" + std::to_string(nodesBefore) + " -> " + std::to_string(nodesAfter) + " nodes)");
				s.wait = 4;
				s.step = Step::LineCloseUndo;
				break;
			}

			case Step::LineCloseUndo:
			{
				EditorHistory::Undo();
				const ProjectFile::SceneryItem *item = FindItem(s.lineId);
				Check(item && SameItem(*item, *s.lineBefore), "undo puts the line back as it was");
				EditorTools::SetTool(EditorTools::Tool::Select);
				s.wait = 4;
				s.step = Step::RoadsCreate;
				break;
			}

			case Step::RoadsCreate:
			{
				// Three road nodes and two roads meeting at the middle one (a straight with a shape point, then a curve),
				// beside the tested pavement, on X-Plane's own road network
				ProjectFile::ProjectDocument *document = EditorProjects::GetDocument();
				if (!document)
				{
					EDITOR_INFO_TAG(LOG_TAG, "No project: skipping the road tests");
					s.step = Step::Delete;
					break;
				}
				double latitude = 0.0, longitude = 0.0;
				XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				if (airport && s.pavement != ~0u)
				{
					const XPlane::AptNodeChain &ring = airport->airport.pavements[s.pavement].rings[0];
					for (const XPlane::AptNode &node : ring.nodes)
					{
						latitude += node.latitude / static_cast<double>(ring.nodes.size());
						longitude += node.longitude / static_cast<double>(ring.nodes.size());
					}
				}
				else
					projectProjection.ToGeo({ 0.0, 0.0 }, latitude, longitude);
				const auto at = [&](const double east, const double north)
				{
					return std::pair{ latitude + north / projectProjection.GetMetersPerDegreeLatitude(), longitude + east / projectProjection.GetMetersPerDegreeLongitude() };
				};

				// A local road type of the network (the first one named "local...", else the first it can draw)
				const std::string resource = "lib/g10/roads.net";
				int subtype = 1;
				const XPlane::RoadNetworkAsset *network = EditorProjects::GetRoadNetwork(resource);
				if (network)
				{
					bool found = false;
					for (const XPlane::RoadNetworkAsset::VirtualType &type : network->virtualTypes)
					{
						if (type.id <= 0 || type.id > 255 || !network->FindRoadType(type.id))
							continue;
						if (!found || type.description.find("local") != std::string::npos)
						{
							subtype = type.id;
							found = true;
							if (type.description.find("local") != std::string::npos)
								break;
						}
					}
				}
				Check(network != nullptr, "X-Plane's road network " + resource + " loads (road type " + std::to_string(subtype) + ")");

				std::vector<ProjectFile::SceneryItem> items;
				const char *names[] = { "SelfTest West", "SelfTest Middle", "SelfTest East" };
				const std::pair<double, double> places[] = { at(-60.0, -60.0), at(0.0, -60.0), at(50.0, -20.0) };
				for (int i = 0; i < 3; ++i)
				{
					ProjectFile::SceneryItem node;
					node.kind = ProjectFile::ItemKind::RoadNode;
					node.id = ProjectFile::MakeItemId();
					node.name = names[i];
					node.latitude = places[i].first;
					node.longitude = places[i].second;
					items.push_back(node);
				}
				const auto geo = [](const std::pair<double, double> &place)
				{
					ProjectFile::GeoNode node;
					node.latitude = place.first;
					node.longitude = place.second;
					return node;
				};
				ProjectFile::SceneryItem straight;
				straight.kind = ProjectFile::ItemKind::Road;
				straight.id = ProjectFile::MakeItemId();
				straight.name = "SelfTest straight road";
				straight.resource = resource;
				straight.roadSubtype = subtype;
				straight.startNode = items[0].id;
				straight.endNode = items[1].id;
				straight.rings = { { geo(places[0]), geo(at(-30.0, -62.0)), geo(places[1]) } };
				ProjectFile::SceneryItem curve = straight;
				curve.id = ProjectFile::MakeItemId();
				curve.name = "SelfTest curved road";
				curve.startNode = items[1].id;
				curve.endNode = items[2].id;
				ProjectFile::GeoNode start = geo(places[1]), end = geo(places[2]);
				start.hiLongitude = 30.0 / projectProjection.GetMetersPerDegreeLongitude();	// Leaves east, arrives from the south
				end.loLatitude = -25.0 / projectProjection.GetMetersPerDegreeLatitude();
				curve.rings = { { start, end } };
				items.push_back(straight);
				items.push_back(curve);

				s.roadItems.clear();
				bool inserted = true;
				for (const ProjectFile::SceneryItem &item : items)
				{
					inserted &= EditorProjects::InsertItem(item, std::string(), document->GetProject().items.size());
					s.roadItems.push_back(item.id);
				}
				bool valid = true;
				for (const std::string &problem : ProjectFile::ValidateProject(document->GetProject()))
					valid &= problem.find("SelfTest") == std::string::npos;
				Check(inserted && valid, "add 3 road nodes and 2 roads to the project (they validate)");
				s.wait = 150;	// The project scenery rebuilds when what it draws changes
				s.step = Step::RoadsDrawn;
				break;
			}

			case Step::RoadsDrawn:
			{
				Check(EditorProjects::GetPlacedEntity(s.roadItems[3]) != 0 && EditorProjects::GetPlacedEntity(s.roadItems[4]) != 0, "both roads are drawn (an entity each)");
				EditorTools::SetTool(EditorTools::Tool::Nodes);
				EditorSelection::Select(context, Target::ForItem(s.roadItems[1]));
				s.wait = 2;
				s.step = Step::RoadsJunction;
				break;
			}

			case Step::RoadsJunction:
			{
				// The middle node moved 10 m north: both roads' ends there follow it, keeping their handles
				s.roadsBefore.clear();
				for (const std::string &id : s.roadItems)
					if (const ProjectFile::SceneryItem *item = FindItem(id))
						s.roadsBefore.push_back(*item);
				NodeTool::SelectAllNodes();
				const bool moved = NodeTool::TranslateSelectedNodes(0.0, 10.0);
				s.roadMoved = moved;
				const ProjectFile::SceneryItem *middle = FindItem(s.roadItems[1]);
				const ProjectFile::SceneryItem *straight = FindItem(s.roadItems[3]);
				const ProjectFile::SceneryItem *curve = FindItem(s.roadItems[4]);
				const double north = 10.0 / projectProjection.GetMetersPerDegreeLatitude();
				const bool follows = s.roadsBefore.size() == 5 && middle && straight && curve && std::abs(middle->latitude - s.roadsBefore[1].latitude - north) < 1e-9 &&
					straight->rings[0].back().latitude == middle->latitude && curve->rings[0].front().latitude == middle->latitude &&
					curve->rings[0].front().hiLongitude == s.roadsBefore[4].rings[0].front().hiLongitude;
				Check(moved && follows, "drag a junction 10 m north: both roads meeting there follow, handles kept");
				s.wait = 4;
				s.step = Step::RoadsJunctionUndo;
				break;
			}

			case Step::RoadsJunctionUndo:
			{
				if (s.roadMoved)
					EditorHistory::Undo();
				bool back = s.roadsBefore.size() == 5;
				for (size_t i = 0; i < s.roadItems.size() && i < s.roadsBefore.size(); ++i)
				{
					const ProjectFile::SceneryItem *item = FindItem(s.roadItems[i]);
					back &= item && SameItem(*item, s.roadsBefore[i]);
				}
				Check(back, "one undo puts the junction and both roads back");
				EditorSelection::Select(context, Target::ForItem(s.roadItems[3]));
				s.wait = 2;
				s.step = Step::RoadsEnd;
				break;
			}

			case Step::RoadsEnd:
			{
				// The straight road's end dragged 5 m east: its junction and the curve starting there follow; its ends can't be deleted
				const ProjectFile::SceneryItem *road = FindItem(s.roadItems[3]);
				const uint32_t last = road ? static_cast<uint32_t>(road->rings[0].size() - 1) : 0;
				const bool moved = road && NodeTool::SelectNode(0, 0, last, false) && NodeTool::TranslateSelectedNodes(5.0, 0.0);
				const ProjectFile::SceneryItem *middle = FindItem(s.roadItems[1]);
				const ProjectFile::SceneryItem *curve = FindItem(s.roadItems[4]);
				const double east = 5.0 / projectProjection.GetMetersPerDegreeLongitude();
				Check(moved && middle && curve && s.roadsBefore.size() == 5 && std::abs(middle->longitude - s.roadsBefore[1].longitude - east) < 1e-9 &&
					curve->rings[0].front().longitude == middle->longitude, "drag a road's end node: its junction and the other road there follow");

				NodeTool::SelectAllNodes();
				const size_t before = FindItem(s.roadItems[3])->rings[0].size();
				NodeTool::DeleteSelectedNodes();
				const ProjectFile::SceneryItem *after = FindItem(s.roadItems[3]);
				Check(after && after->rings[0].size() == 2 && before == 3, "deleting every node of a road keeps its two ends (its junctions)");
				s.wait = 4;
				s.step = Step::RoadsEndUndo;
				break;
			}

			case Step::RoadsEndUndo:
			{
				EditorHistory::Undo();	// The delete
				EditorHistory::Undo();	// The move
				bool back = s.roadsBefore.size() == 5;
				for (size_t i = 0; i < s.roadItems.size() && i < s.roadsBefore.size(); ++i)
				{
					const ProjectFile::SceneryItem *item = FindItem(s.roadItems[i]);
					back &= item && SameItem(*item, s.roadsBefore[i]);
				}
				Check(back, "undo puts the roads and their junction back bit for bit");
				EditorTools::SetTool(EditorTools::Tool::Select);
				s.wait = 4;
				s.step = Step::FacadesCreate;
				break;
			}

			case Step::FacadesCreate:
			{
				// X-Plane's 3D sidewalk (lib/airport/ground/sidewalk_15cm) drawn with a curved front, a skewed outline to
				// square, and a hangar door (a RING 0 line) at its natural length, 100 m south of the tested pavement
				ProjectFile::ProjectDocument *document = EditorProjects::GetDocument();
				if (!document)
				{
					EDITOR_INFO_TAG(LOG_TAG, "No project: skipping the facade tests");
					s.step = Step::Delete;
					break;
				}
				s.facadeItems.clear();
				s.facadeEdits = 0;
				s.itemsBefore = document->GetProject().CountItems();
				XPlane::Point2 base{ 0.0, 0.0 };
				XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				if (airport && s.pavement != ~0u)
				{
					double latitude = 0.0, longitude = 0.0;
					const XPlane::AptNodeChain &ring = airport->airport.pavements[s.pavement].rings[0];
					for (const XPlane::AptNode &node : ring.nodes)
					{
						latitude += node.latitude / static_cast<double>(ring.nodes.size());
						longitude += node.longitude / static_cast<double>(ring.nodes.size());
					}
					base = projectProjection.ToLocal(latitude, longitude);
				}
				const double x0 = base.x - 40.0, z0 = base.z + 100.0;

				const std::string sidewalk = "lib/airport/ground/sidewalk_15cm/sw_concrete.fac";
				const std::string door = "lib/airport/hangars/door/Uni/gray_1.fac";
				const XPlane::FacadeAsset *sidewalkAsset = FacadeTool::GetAsset(sidewalk);
				const XPlane::FacadeAsset *doorAsset = FacadeTool::GetAsset(door);
				Check(sidewalkAsset && XPlane::GetFacadeWallCount(*sidewalkAsset) == 7 && XPlane::GetFacadeFamily(*sidewalkAsset) == XPlane::FacadeFamily::Ground,
					"X-Plane's 3D sidewalk facade loads: 7 curb wall types, a ground facade");
				const std::vector<double> natural = doorAsset ? XPlane::GetFacadeNaturalLengths(*doorAsset, XPlane::ChooseFacadeFloor(*doorAsset, 4.0), 0) : std::vector<double>();
				s.doorLength = 0.0;
				for (const double length : natural)
				{
					if (length >= 8.0)
					{
						s.doorLength = length;
						break;
					}
				}
				Check(doorAsset && !doorAsset->ring && s.doorLength > 0.0, "a hangar door facade is a line with natural wall lengths (" + std::to_string(s.doorLength) + " m)");

				// The sidewalk's first wall bows 6 m south
				Splines::Chain curved = FacadeEdit::MakeChain({ { x0, z0 }, { x0 + 30.0, z0 }, { x0 + 30.0, z0 - 8.0 }, { x0, z0 - 8.0 } }, true);
				curved.nodes[0].hasOut = true;
				curved.nodes[0].handleOut = { x0 + 8.0, z0 + 6.0 };
				curved.nodes[0].split = true;
				curved.nodes[1].hasIn = true;
				curved.nodes[1].handleIn = { x0 + 22.0, z0 + 6.0 };
				curved.nodes[1].split = true;
				const Splines::Chain skewed = FacadeEdit::MakeChain({ { x0 + 40.0, z0 }, { x0 + 60.0, z0 + 0.6 }, { x0 + 59.4, z0 - 12.0 }, { x0 + 39.7, z0 - 12.3 } }, true);
				const Splines::Chain line = FacadeEdit::MakeChain({ { x0 + 70.0, z0 }, { x0 + 70.0 + std::max(1.0, s.doorLength), z0 } }, false);
				const uint64_t history = EditorHistory::GetRevision();
				s.facadeItems.push_back(FacadeTool::Create(context, sidewalk, curved, 0.15f, "SelfTest sidewalk"));
				s.facadeItems.push_back(FacadeTool::Create(context, sidewalk, skewed, 0.15f, "SelfTest outline"));
				s.facadeItems.push_back(FacadeTool::Create(context, door, line, 4.0f, "SelfTest door"));
				s.facadeEdits = 3;
				const bool created = std::ranges::all_of(s.facadeItems, [](const std::string &id) { return FindItem(id) != nullptr; });
				Check(created && EditorHistory::GetRevision() == history + 3, "draw a curved sidewalk, a skewed outline and a hangar door line (3 undo steps)");
				s.wait = 150;	// The project scenery rebuilds
				s.step = created ? Step::FacadesDrawn : Step::FacadesUndo;
				break;
			}

			case Step::FacadesDrawn:
			{
				Check(std::ranges::all_of(s.facadeItems, [](const std::string &id) { return EditorProjects::GetPlacedEntity(id) != 0; }), "the facades are drawn (an entity each)");
				const std::vector<FacadeEdit::WallInfo> doorWalls = FacadeTool::GetWalls(s.facadeItems[2]);
				Check(doorWalls.size() == 1 && std::abs(doorWalls[0].length - s.doorLength) < 0.01, "the door line is one wall of its natural length");
				s.step = Step::FacadesEdit;
				break;
			}

			case Step::FacadesEdit:
			{
				const std::string sidewalk = s.facadeItems[0], outline = s.facadeItems[1], door = s.facadeItems[2];
				const auto counted = [&s](const bool done)
				{
					s.facadeEdits += done ? 1 : 0;
					return done;
				};

				// A curb color on the curved wall: walls become picked
				const bool typed = counted(FacadeTool::SetWallTypes({ sidewalk }, { 0 }, 2));
				const ProjectFile::SceneryItem *item = FindItem(sidewalk);
				Check(typed && item && item->pickWalls && item->rings[0][0].wallType == 2, "set the curved wall's type (white_curb): the facade's walls become picked");

				// The 3D sidewalk article's recipe: the curve as ~0.65 m straight pieces, each keeping the curb
				const size_t before = item ? item->rings[0].size() : 0;
				const bool cut = counted(FacadeTool::SubdivideCurves({ sidewalk }, 0.65f));
				item = FindItem(sidewalk);
				const std::vector<FacadeEdit::WallInfo> walls = FacadeTool::GetWalls(sidewalk);
				const bool straight = std::ranges::none_of(walls, [](const FacadeEdit::WallInfo &wall) { return wall.curved; });
				const size_t white = item ? static_cast<size_t>(std::ranges::count_if(item->rings[0], [](const ProjectFile::GeoNode &node) { return node.wallType == 2; })) : 0;
				Check(cut && straight && item && item->rings[0].size() > before + 30 && white + 3 == item->rings[0].size(),
					"subdivide the curved wall into ~0.65 m straight pieces, each keeping its white curb (" + std::to_string(item ? item->rings[0].size() : 0) + " nodes)");

				// The skewed outline squared, its third wall made the front, then reversed
				const bool squared = counted(FacadeTool::SquareCorners({ outline }));
				std::vector<FacadeEdit::WallInfo> outlineWalls = FacadeTool::GetWalls(outline);
				bool right = outlineWalls.size() == 4;
				for (size_t i = 0; right && i < 4; ++i)
				{
					const FacadeEdit::WallInfo &a = outlineWalls[i], &b = outlineWalls[(i + 1) % 4];
					const double dot = ((a.end.x - a.start.x) * (b.end.x - b.start.x) + (a.end.z - a.start.z) * (b.end.z - b.start.z)) / (a.length * b.length);
					right = std::abs(dot) < 1e-6;
				}
				Check(squared && right, "square the skewed outline's corners");
				const double heading = outlineWalls.size() == 4 ? outlineWalls[2].heading : -1.0;
				const bool front = counted(FacadeTool::SetFrontWall(outline, 2));
				outlineWalls = FacadeTool::GetWalls(outline);
				Check(front && !outlineWalls.empty() && std::abs(outlineWalls[0].heading - heading) < 1e-6, "make the outline's third wall its front");
				const bool reversed = counted(FacadeTool::Reverse({ outline }));
				Check(reversed && FacadeTool::GetWalls(outline).size() == 4, "reverse the outline");

				// The asphalt sidewalk instead: the curbs keep their names
				const std::string asphalt = "lib/airport/ground/sidewalk_15cm/sw_asphalt.fac";
				const bool replaced = counted(FacadeTool::Replace({ sidewalk }, asphalt));
				item = FindItem(sidewalk);
				const XPlane::FacadeAsset *asphaltAsset = FacadeTool::GetAsset(asphalt);
				const std::vector<std::string> names = asphaltAsset ? XPlane::GetFacadeWallNames(*asphaltAsset) : std::vector<std::string>();
				const bool kept = item && !item->rings[0].empty() && static_cast<size_t>(item->rings[0][0].wallType) < names.size() && names[static_cast<size_t>(item->rings[0][0].wallType)] == "white_curb";
				Check(replaced && item && item->resource == asphalt && kept, "replace with the asphalt sidewalk: walls keep their curbs by name");

				// A sidewalk around the outline, and a copy of the door
				const std::vector<std::string> around = FacadeTool::AddAround(context, { outline }, "lib/airport/ground/sidewalk_15cm/sw_concrete.fac", 0.5f);
				s.facadeEdits += static_cast<int>(around.size());
				s.facadeItems.insert(s.facadeItems.end(), around.begin(), around.end());
				bool outward = false;
				if (around.size() == 1)
				{
					const ProjectFile::SceneryItem *ring = FindItem(around[0]);
					Splines::Shape shape;
					if (ring)
						shape = Splines::FromGeoRings({ ring->rings[0] }, true, projectProjection);
					outward = ring && !shape.chains.empty() && FacadeEdit::GetSignedArea(shape.chains[0]) > 200.0;
				}
				Check(around.size() == 1 && outward, "add a sidewalk around the outline (counter-clockwise, its curbs facing out)");
				const std::vector<std::string> copies = FacadeTool::Duplicate(context, { door });
				s.facadeEdits += static_cast<int>(copies.size());
				s.facadeItems.insert(s.facadeItems.end(), copies.begin(), copies.end());
				Check(copies.size() == 1 && FindItem(copies[0]) && FindItem(copies[0])->resource == FindItem(door)->resource, "duplicate the door");

				// Then both context menus are drawn on them (held for frame captures with --facade-showcase)
				s.wait = s.facadeShowcase ? 150 : 30;
				s.step = Step::FacadeShowcase;
				break;
			}

			case Step::FacadeShowcase:
			{
				// The facade tool on the subdivided sidewalk and the sidewalk around the outline: wall labels, picked walls
				FacadeTool::SetResource("lib/airport/ground/sidewalk_15cm/sw_concrete.fac");
				EditorTools::SetTool(EditorTools::Tool::Facade);
				std::vector<Target> targets = { Target::ForItem(s.facadeItems[0]) };
				if (s.facadeItems.size() > 3)
					targets.push_back(Target::ForItem(s.facadeItems[3]));
				EditorSelection::Select(context, targets);
				FacadeTool::SelectWalls(s.facadeItems[0], { 0, 1, 2, 3 });
				EditorTools::FrameSelection();
				s.wait = s.facadeShowcase ? 60 : 10;
				s.step = Step::FacadeShowcaseMenu;
				break;
			}

			case Step::FacadeShowcaseMenu:
			{
				// The quad menu, opened on the sidewalk's back wall as a right-click there would
				const std::vector<FacadeEdit::WallInfo> walls = FacadeTool::GetWalls(s.facadeItems[0]);
				ImVec2 at(view.imageMin.x + view.imageSize.x * 0.5f, view.imageMin.y + view.imageSize.y * 0.5f);
				if (walls.size() > 2)
				{
					const FacadeEdit::WallInfo &wall = walls[walls.size() - 2];
					view.WorldToScreen({ (wall.start.x + wall.end.x) * 0.5, 0.15, (wall.start.z + wall.end.z) * 0.5 }, at);
				}
				Point3 ground;
				const bool onGround = view.RayToPlane(at, 0.0, ground);
				ViewportMenus::OpenQuadMenu(context, at, Target::ForItem(s.facadeItems[0]), onGround ? std::optional<Point3>(ground) : std::nullopt);
				s.holdFrames = s.facadeShowcase ? 1200 : 10;
				if (s.facadeShowcase)
					EDITOR_INFO_TAG(LOG_TAG, "Facade showcase: wall labels and the quad menu on the sidewalk for {} frames (from frame {})", s.holdFrames, s.frames);
				s.step = Step::FacadeShowcaseHold;
				break;
			}

			case Step::FacadeShowcaseHold:
				if (--s.holdFrames > 0)
					break;
				Check(ViewportMenus::IsQuadMenuOpen(), "the quad menu opens on the sidewalk (facade panels) and stays up while drawn");
				ViewportMenus::CloseMenus();
				// The hotbox, as holding Space over the viewport shows it
				ViewportMenus::PinHotbox(context, ImVec2(view.imageMin.x + view.imageSize.x * 0.5f, view.imageMin.y + view.imageSize.y * 0.5f));
				s.holdFrames = s.facadeShowcase ? 1200 : 10;
				if (s.facadeShowcase)
					EDITOR_INFO_TAG(LOG_TAG, "Facade showcase: the hotbox for {} frames (from frame {})", s.holdFrames, s.frames);
				s.step = Step::FacadeHotboxHold;
				break;

			case Step::FacadeHotboxHold:
				if (--s.holdFrames > 0)
					break;
				Check(ViewportMenus::IsHotboxOpen(), "the hotbox shows its rows (menus, recent commands and facades, the selection's menus)");
				ViewportMenus::CloseMenus();
				FacadeTool::SelectWalls({}, {});
				EditorTools::SetTool(EditorTools::Tool::Select);
				s.wait = 4;
				s.step = Step::AuthorBuilding;
				break;

			case Step::AuthorBuilding:
			{
				// A new type 1 building from a texture (the hangar door's, from the X-Plane library), saved into the
				// project's facades folder, and a preview footprint built with it
				namespace fs = std::filesystem;
				const fs::path door = EditorProjects::ResolveResourceFile("lib/airport/hangars/door/Uni/gray_1.fac");
				XPlane::FacadeAsset doorAsset;
				fs::path texture;
				if (!door.empty() && XPlane::LoadFacadeAsset(door, doorAsset))
					texture = XPlane::TextureLoader::ResolveTexturePath(door.parent_path(), doorAsset.wallTexture);
				const fs::path folder = EditorProjects::GetProjectFolder() / "facades";
				if (!fs::exists(folder))
					s.authoredFolder = folder;
				const fs::path copied = texture.empty() ? fs::path() : folder / texture.filename();
				const bool copiedBefore = !copied.empty() && fs::exists(copied);
				std::string error;
				const bool made = !texture.empty() && FacadeAuthoring::NewBuilding(texture, &error);
				if (made && !copiedBefore)
					s.authoredFiles.push_back(copied);
				Check(made && FacadeAuthoring::GetKind() == FacadeAuthoring::Kind::Building && FacadeAuthoring::GetProblems().empty(),
					"author a type 1 building from a texture (" + VFS::ToUtf8(texture.filename()) + (error.empty() ? std::string() : ": " + error) + ")");
				if (!made)
				{
					s.step = Step::FacadesUndo;
					break;
				}
				FacadeAuthoring::SetName("SelfTest_building");
				XPlane::FacadeAsset &asset = FacadeAuthoring::GetAsset();
				// Narrower end panels: the left / center edge moves 32 pixels, both panels follow
				XPlane::FacadeAsset::Wall &wall = asset.walls[0];
				const float from = wall.leftPanels[0].second;
				const float to = XPlane::FacadeFromPixels(std::round(from * wall.textureWidth) - 32.0f, wall.textureWidth);
				const float moved = XPlane::MoveFacadeTextureCut(wall, false, from, to);
				FacadeAuthoring::MarkEdited();
				Check(moved == to && wall.centerPanels[0].first == to, "drag the left panel's edge: the center panel follows");

				const bool saved = FacadeAuthoring::Save(&error);
				s.authoredFiles.push_back(FacadeAuthoring::GetFilePath());
				XPlane::FacadeAsset reread;
				const bool read = saved && XPlane::LoadFacadeAsset(FacadeAuthoring::GetFilePath(), reread);
				Check(read && XPlane::WriteFacadeAsset(reread) == XPlane::WriteFacadeAsset(asset), "save it into the project's facades folder and read it back the same");
				FacadeAuthoring::RequestOpen();
				const uint64_t history = EditorHistory::GetRevision();
				const std::string preview = FacadeAuthoring::PlacePreview(context);
				if (!preview.empty())
				{
					s.facadeItems.push_back(preview);
					++s.facadeEdits;
				}
				Check(!preview.empty() && EditorHistory::GetRevision() == history + 1 && FacadeAuthoring::GetPreviewItem() == preview,
					"place a preview footprint built with it (one undo step)");
				if (s.facadeShowcase && !preview.empty())
				{
					// Held for frame captures: the FACADE EDITOR panel beside the framed preview
					EditorSelection::Select(context, Target::ForItem(preview));
					EditorTools::FrameSelection();
					EDITOR_INFO_TAG(LOG_TAG, "Facade showcase: the facade editor and its preview for 1200 frames (from frame {})", s.frames);
				}
				s.wait = s.facadeShowcase ? 1200 : 150;	// The project scenery rebuilds
				s.step = Step::AuthorBuildingDrawn;
				break;
			}

			case Step::AuthorBuildingDrawn:
			{
				const std::string &preview = FacadeAuthoring::GetPreviewItem();
				Check(!preview.empty() && EditorProjects::GetPlacedEntity(preview) != 0, "the authored building is drawn");
				// Live preview: a change is saved (and redrawn) shortly after it is made
				FacadeAuthoring::LiveSave() = true;
				XPlane::FacadeAsset::Wall &wall = FacadeAuthoring::GetAsset().walls[0];
				wall.scaleS *= 0.5f;
				wall.scaleT *= 0.5f;
				s.authoredScale = wall.scaleS;
				FacadeAuthoring::MarkEdited();
				s.wait = 200;	// The delayed save, then the scenery rebuild
				s.step = Step::AuthorBuildingLive;
				break;
			}

			case Step::AuthorBuildingLive:
			{
				XPlane::FacadeAsset reread;
				const bool read = XPlane::LoadFacadeAsset(FacadeAuthoring::GetFilePath(), reread);
				const std::string &building = FacadeAuthoring::GetPreviewItem();
				Check(read && !reread.walls.empty() && reread.walls[0].scaleS == s.authoredScale && !FacadeAuthoring::IsDirty() &&
					!building.empty() && EditorProjects::GetPlacedEntity(building) != 0, "live preview saves the change and the footprint is drawn again");
				s.step = Step::AuthorCurb;
				break;
			}

			case Step::AuthorCurb:
			{
				// A sidewalk curb from X-Plane's 15 cm cross-section, textured with the building's texture
				const std::string texture = FacadeAuthoring::GetAsset().wallTexture;
				std::string error;
				const bool made = FacadeAuthoring::NewCurb(XPlane::GetCurbProfilePresets().front(), &error);
				XPlane::CurbFacadeSpec &spec = FacadeAuthoring::GetCurbSpec();
				spec.wallTexture = texture;
				spec.textureLength = 2.0f;
				FacadeAuthoring::SetName("SelfTest_curb");
				FacadeAuthoring::MarkEdited();
				const bool saved = made && FacadeAuthoring::Save(&error);
				const std::filesystem::path file = FacadeAuthoring::GetFilePath();
				std::filesystem::path specFile = file;
				specFile.replace_extension(".fac.json");
				s.authoredFiles.push_back(file);
				s.authoredFiles.push_back(specFile);
				const std::vector<std::pair<float, float>> profile = spec.profile;
				// Opened again: the cross-section comes back from the spec saved beside it
				const bool reopened = saved && FacadeAuthoring::Edit(FacadeAuthoring::GetResource(), &error) && FacadeAuthoring::GetKind() == FacadeAuthoring::Kind::Curb &&
					FacadeAuthoring::GetCurbSpec().profile == profile;
				Check(saved && std::filesystem::exists(specFile) && reopened && FacadeAuthoring::GetProblems().empty(),
					"author a 15 cm sidewalk curb, save it and open it again from its spec" + (error.empty() ? std::string() : ": " + error));
				const uint64_t history = EditorHistory::GetRevision();
				const std::string preview = saved ? FacadeAuthoring::PlacePreview(context) : std::string();
				if (!preview.empty())
				{
					s.facadeItems.push_back(preview);
					++s.facadeEdits;
				}
				const XPlane::FacadeAsset *placed = FacadeTool::GetAsset(FacadeAuthoring::GetResource());
				Check(!preview.empty() && EditorHistory::GetRevision() == history + 1 && placed && XPlane::GetFacadeFamily(*placed) == XPlane::FacadeFamily::Ground &&
					placed->floors.size() == 1 && placed->floors[0].curvedSegments.size() == placed->floors[0].segments.size(),
					"place the curb: a ground facade with curved segment variants");
				if (s.facadeShowcase && !preview.empty())
				{
					// Held for frame captures: the curb's cross-section in the FACADE EDITOR beside the framed curb
					EditorSelection::Select(context, Target::ForItem(preview));
					EditorTools::FrameSelection();
					EDITOR_INFO_TAG(LOG_TAG, "Facade showcase: the curb editor and its preview for 1200 frames (from frame {})", s.frames);
				}
				s.wait = s.facadeShowcase ? 1200 : 150;
				s.step = Step::AuthorCurbDrawn;
				break;
			}

			case Step::AuthorCurbDrawn:
			{
				const std::string &preview = FacadeAuthoring::GetPreviewItem();
				Check(!preview.empty() && EditorProjects::GetPlacedEntity(preview) != 0, "the authored curb is drawn");
				s.wait = 4;
				s.step = Step::AuthorType2Copy;
				break;
			}

			case Step::AuthorType2Copy:
			{
				// "Edit a copy" of a library type 2 facade (a school: OBJs beside it and from the library, textures named
				// .png and shipped as .dds): its textures, OBJs and their textures are copied into the facades folder
				namespace fs = std::filesystem;
				const std::string resource = "lib/g10/autogen/civic/school_E_6m_1.fac";
				const fs::path folder = EditorProjects::GetProjectFolder() / "facades";
				const auto listFolder = [&folder]
				{
					std::vector<fs::path> files;
					std::error_code ec;
					for (const fs::directory_entry &entry : fs::directory_iterator(folder, ec))
						files.push_back(entry.path());
					return files;
				};
				const std::vector<fs::path> before = listFolder();
				std::string error;
				const bool opened = FacadeAuthoring::CanEdit(resource) && FacadeAuthoring::Edit(resource, &error);
				for (const fs::path &file : listFolder())
				{
					if (std::ranges::find(before, file) == before.end())
						s.authoredFiles.push_back(file);
				}
				const XPlane::FacadeAsset &asset = FacadeAuthoring::GetAsset();
				const bool type2 = opened && FacadeAuthoring::GetKind() == FacadeAuthoring::Kind::Type2 && asset.IsType2() && !asset.floors.empty();
				const bool textures = type2 && !FacadeAuthoring::ResolveTexture(asset.wallTexture).empty() && VFS::IsInside(FacadeAuthoring::ResolveTexture(asset.wallTexture), folder);
				const size_t local = type2 ? static_cast<size_t>(std::ranges::count_if(asset.objects, [&folder](const std::string &object) { return fs::exists(folder / VFS::FromUtf8(object)); })) : 0;
				const bool library = type2 && std::ranges::any_of(asset.objects, [](const std::string &object) { return object.starts_with("lib/"); });
				Check(type2 && textures && local >= 2 && library, "edit a copy of a library type 2 facade: its textures and " + std::to_string(local) +
					" OBJs copied into the facades folder, library OBJs kept (" + std::to_string(s.authoredFiles.size()) + " files" + (error.empty() ? std::string() : ", " + error) + ")");
				if (!type2)
				{
					s.step = Step::FacadesUndo;
					break;
				}

				// The panel's own undo: a roof scale and a wall name changed, undone and redone, the project's history untouched
				const uint64_t history = EditorHistory::GetRevision();
				const float roofScale = asset.roofScaleS;
				const std::string wallName = asset.floors[0].walls.empty() ? std::string() : asset.floors[0].walls[0].name;
				FacadeAuthoring::GetAsset().roofScaleS = roofScale * 2.0f;
				FacadeAuthoring::MarkEdited();
				if (!FacadeAuthoring::GetAsset().floors[0].walls.empty())
					FacadeAuthoring::GetAsset().floors[0].walls[0].name = "selftest_wall";
				FacadeAuthoring::MarkEdited();
				const size_t segments = FacadeAuthoring::GetAsset().floors[0].segments.size();
				const bool undoneName = FacadeAuthoring::Undo() && (FacadeAuthoring::GetAsset().floors[0].walls.empty() || FacadeAuthoring::GetAsset().floors[0].walls[0].name == wallName);
				const bool undoneScale = FacadeAuthoring::Undo() && FacadeAuthoring::GetAsset().roofScaleS == roofScale && !FacadeAuthoring::CanUndo();
				const bool redone = FacadeAuthoring::Redo() && FacadeAuthoring::GetAsset().roofScaleS == roofScale * 2.0f && FacadeAuthoring::CanRedo();
				Check(undoneName && undoneScale && redone && FacadeAuthoring::GetAsset().floors[0].segments.size() == segments && EditorHistory::GetRevision() == history,
					"the facade editor undoes and redoes its own edits (segments kept, the project's history untouched)");

				// Saved, it reads back with its segments and the edit
				FacadeAuthoring::SetName("SelfTest_type2");
				const bool saved = FacadeAuthoring::Save(&error);
				s.authoredFiles.push_back(FacadeAuthoring::GetFilePath());
				XPlane::FacadeAsset reread;
				const bool read = saved && XPlane::LoadFacadeAsset(FacadeAuthoring::GetFilePath(), reread);
				Check(read && XPlane::WriteFacadeAsset(reread) == XPlane::WriteFacadeAsset(FacadeAuthoring::GetAsset()) && reread.roofScaleS == roofScale * 2.0f &&
					reread.floors.size() == FacadeAuthoring::GetAsset().floors.size(), "save the type 2 copy and read it back the same");
				const uint64_t placeHistory = EditorHistory::GetRevision();
				const std::string preview = saved ? FacadeAuthoring::PlacePreview(context) : std::string();
				if (!preview.empty())
				{
					s.facadeItems.push_back(preview);
					++s.facadeEdits;
				}
				Check(!preview.empty() && EditorHistory::GetRevision() == placeHistory + 1, "place a footprint built with the type 2 copy");
				s.wait = 150;
				s.step = Step::AuthorType2Drawn;
				break;
			}

			case Step::AuthorType2Drawn:
			{
				const std::string &preview = FacadeAuthoring::GetPreviewItem();
				Check(!preview.empty() && EditorProjects::GetPlacedEntity(preview) != 0, "the type 2 copy is drawn (its copied OBJs resolve)");
				s.wait = 4;
				s.step = Step::FacadesUndo;
				break;
			}

			case Step::FacadesUndo:
			{
				for (int i = 0; i < s.facadeEdits; ++i)
					EditorHistory::Undo();
				const ProjectFile::ProjectDocument *document = EditorProjects::GetDocument();
				const bool gone = std::ranges::none_of(s.facadeItems, [](const std::string &id) { return !id.empty() && FindItem(id) != nullptr; });
				Check(document && gone && document->GetProject().CountItems() == s.itemsBefore,
					"undo every facade step (" + std::to_string(s.facadeEdits) + "): the project is as it was");
				s.facadeItems.clear();
				// The facades and textures the authoring steps wrote go again (and the facades folder when the test made it)
				std::error_code ec;
				for (const std::filesystem::path &file : s.authoredFiles)
					std::filesystem::remove(file, ec);
				if (!s.authoredFolder.empty() && std::filesystem::is_empty(s.authoredFolder, ec))
					std::filesystem::remove(s.authoredFolder, ec);
				if (!s.authoredFiles.empty())
					EditorProjects::ReloadArt();
				s.authoredFiles.clear();
				s.authoredFolder.clear();
				s.wait = 4;
				s.step = Step::Delete;
				break;
			}

			case Step::Delete:
			{
				const ProjectFile::SceneryItem *item = FindItem(s.itemId);
				if (!item)
				{
					s.step = Step::Box;
					break;
				}
				s.itemBefore = *item;
				EditorSelection::Select(context, Target::ForItem(s.itemId));
				EditorTools::DeleteSelection(context);
				Check(FindItem(s.itemId) == nullptr, "delete a project item");
				s.wait = 5;
				s.step = Step::DeleteUndo;
				break;
			}

			case Step::DeleteUndo:
			{
				EditorHistory::Undo();
				const ProjectFile::SceneryItem *item = FindItem(s.itemId);
				Check(item && SameItem(*item, *s.itemBefore), "undo brings the deleted item back as it was");
				s.wait = 10;
				s.step = Step::Box;
				break;
			}

			case Step::Box:
				s.ticket = ScenePicking::Request(static_cast<int32_t>(renderWidth * 0.25f), static_cast<int32_t>(renderHeight * 0.25f), static_cast<uint32_t>(renderWidth * 0.5f), static_cast<uint32_t>(renderHeight * 0.5f));
				s.step = Step::WaitBox;
				break;

			case Step::WaitBox:
			{
				ScenePicking::Result result;
				if (!ScenePicking::TryGetResult(s.ticket, result))
					break;
				entt::registry *registry = EditorScene::GetRegistry();
				std::vector<uint32_t> ids = result.ids;
				std::sort(ids.begin(), ids.end());
				ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
				std::vector<Target> targets;
				for (const uint32_t id : ids)
				{
					const entt::entity handle = registry ? ScenePicking::Resolve(*registry, id) : entt::null;
					if (handle == entt::null)
						continue;
					if (const std::optional<Target> target = EditorSelection::FromPick(EditorScene::GetID(handle)))
						if (std::ranges::none_of(targets, [&target](const Target &known) { return known.SameAs(*target); }))
							targets.push_back(*target);
				}
				EDITOR_INFO_TAG(LOG_TAG, "Box over the middle of the image: {} entities -> {} selectable targets", ids.size(), targets.size());
				Check(!targets.empty(), "box selection finds targets");
				s.step = Step::Traffic;
				break;
			}

			// The SIGN EDITOR's ways into the scene (SignPlacement): a sign added in the middle of the view, selected,
			// undone and redone; placement clicks in the sky and on the ground; Esc; Update selected sign and its undo
			case Step::SignBegin:
			{
				const XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				const bool loaded = airport && XPlane::SceneAirports::IsLoaded();
				Check(loaded, "signs: an airport is open in the scene");
				if (!loaded)
				{
					s.step = Step::Finish;
					break;
				}
				ViewportCamera::Rig rig;
				if (EditorCamera::GetRig(rig))
					s.signRig = rig;
				EditorTools::SetTool(EditorTools::Tool::Select);
				EditorSelection::Clear(context);
				SignPlacement::Cancel();
				s.signsBefore = airport->airport.signs.size();
				EDITOR_INFO_TAG(LOG_TAG, "Sign checks on {}: {} signs", airport->airport.id, s.signsBefore);
				// The checks add at the middle of the view: tilted down when it looks above the horizon there
				Point3 ground;
				const ImVec2 middle(view.imageMin.x + view.imageSize.x * 0.5f,
					view.imageMin.y + view.imageSize.y * 0.5f);
				if (!view.RayToGround(middle, ground) && s.signRig)
				{
					EDITOR_INFO_TAG(LOG_TAG, "The middle of the view is above the horizon: turning the camera down");
					const Point3 eye = rig.Eye();
					rig.pitch = -0.6;
					rig.KeepEye(eye);
					EditorCamera::SetRig(rig);
					s.wait = 30;
				}
				s.step = Step::SignAdd;
				break;
			}

			case Step::SignAdd:
			{
				// (a) AddSign at the middle of the view: one row with the text and size given, the camera's heading, a
				// position that projects back onto the ground the view's ray met, one undo step
				const ImVec2 middle = Pixel(ImVec2(view.imageMin.x + view.imageSize.x * 0.5f,
					view.imageMin.y + view.imageSize.y * 0.5f));
				Point3 hit;
				const bool ground = view.RayToGround(middle, hit);
				Check(ground, "signs: the middle of the view is on the ground");
				if (!ground)
				{
					s.step = Step::SignEnd;
					break;
				}
				double latitude = 0.0, longitude = 0.0;
				XPlane::SceneAirports::GetProjection().ToGeo({ hit.x, hit.z }, latitude, longitude);
				const float heading = static_cast<float>(XPlane::DirectionToHeading({ view.forward.x,
					view.forward.z }));
				s.signHistory = EditorHistory::GetRevision();
				const bool added = SignPlacement::AddSign(context, latitude, longitude, heading, SIGN_ADDED, 2);
				Check(added && SignCount() == s.signsBefore + 1, "signs: AddSign adds one sign row");
				if (!added || SignCount() != s.signsBefore + 1)
				{
					s.step = Step::SignEnd;
					break;
				}
				s.signIndex = static_cast<uint32_t>(SignCount() - 1);
				s.signAdded = *FindSign(s.signIndex);
				s.signHit = hit;
				const XPlane::AptSign &sign = s.signAdded;
				Check(sign.text == SIGN_ADDED && sign.size == 2 && sign.latitude == latitude &&
					sign.longitude == longitude, "signs: ... with the text, size and position given");
				const double cameraHeading = CameraHeading(view);
				Check(HeadingError(sign.heading, cameraHeading) < 0.01, std::format("signs: ... facing the way the "
					"camera looks (heading {:.2f}, the camera's {:.2f})", sign.heading, cameraHeading));
				const double offset = SignOffset(sign, hit);
				Check(offset < 0.1, std::format("signs: ... at a position that projects back onto the ground hit "
					"({:.4f} m off)", offset));
				Check(EditorHistory::GetRevision() != s.signHistory && EditorHistory::GetUndoLabel() == "Add sign",
					"signs: ... as one undo step, \"Add sign\"");
				s.signFrames = 0;
				s.step = Step::SignSelected;
				break;
			}

			case Step::SignSelected:
			{
				// (e) The scene draws the new row on a later frame, and the sign is selected then
				const uint64_t entity = XPlane::SceneAirports::FindEntity(AirportElementKind::Sign, s.signIndex);
				const XPlane::AirportElementComponent *element = EditorAirports::GetSelectedElement(context);
				const bool selected = entity != 0 && EditorSelection::Get().size() == 1 &&
					EditorSelection::IsSelected(Target::ForElement(AirportElementKind::Sign, s.signIndex)) && element &&
					element->kind == AirportElementKind::Sign && element->index == s.signIndex;
				if (!selected && ++s.signFrames < 600)
					break;
				Check(entity != 0, std::format("signs: the scene draws the new sign ({} frame(s) later)",
					s.signFrames + 1));
				Check(selected, "signs: the new sign becomes the selection");
				// Where the scene stands it: the frame AddSign's latitude / longitude came from is the scene's
				if (Entity *drawn = entity != 0 ? EditorScene::FindEntity(EditorScene::FindHandle(entity)) : nullptr)
				{
					const xMath::Matrix world = drawn->GetMatrix();
					const double offset = std::hypot(world.m30 - s.signHit.x, world.m32 - s.signHit.z);
					Check(offset < 0.1, std::format("signs: the scene stands it on the ground hit ({:.4f} m off)",
						offset));
				}
				s.signPhase = 0;
				s.step = Step::SignUndoRedo;
				break;
			}

			case Step::SignUndoRedo:
			{
				// (b) Undo takes the sign away (from the scene too), Redo brings it back as it was
				switch (s.signPhase++)
				{
					case 0:
						Check(EditorHistory::GetUndoLabel() == "Add sign" && EditorHistory::Undo() &&
							SignCount() == s.signsBefore, "signs: Undo takes the added sign away");
						s.wait = 5;		// The scene is rebuilt without it
						break;
					case 1:
					{
						Check(XPlane::SceneAirports::FindEntity(AirportElementKind::Sign, s.signIndex) == 0,
							"signs: ... from the scene too");
						const bool redone = EditorHistory::Redo();
						const XPlane::AptSign *sign = FindSign(s.signIndex);
						Check(redone && SignCount() == s.signsBefore + 1 && sign && SameSign(*sign, s.signAdded),
							"signs: Redo brings it back bit for bit");
						s.wait = 5;
						break;
					}
					default:
						// Selected for the clicks: a click that reached the other tools would change the selection
						EditorSelection::Select(context, Target::ForElement(AirportElementKind::Sign, s.signIndex));
						s.step = Step::SignSky;
						break;
				}
				break;
			}

			case Step::SignSky:
			{
				// (c) Armed, a click above the horizon adds nothing, keeps the hint and the placement, and reaches no
				// other tool. The camera turns up a little first when no part of the view is sky.
				const std::optional<ImVec2> sky = SkyPoint(view);
				if (!sky && !s.signTilted && s.signRig)
				{
					ViewportCamera::Rig rig = *s.signRig;
					const Point3 eye = rig.Eye();
					rig.pitch = 0.1;
					rig.KeepEye(eye);
					EditorCamera::SetRig(rig);
					EDITOR_INFO_TAG(LOG_TAG, "No sky in view: turning the camera up a little");
					s.signTilted = true;
					s.wait = 30;
					break;
				}
				SignPlacement::Arm(SIGN_CLICKED, 1);
				const std::string hint = EditorTools::GetHint();
				Check(SignPlacement::IsArmed() && !hint.empty() && hint == SignPlacement::GetHint(),
					"signs: Place in scene arms the placement, its hint in the viewport");
				Check(sky.has_value(), "signs: part of the view is sky");
				if (!sky)
				{
					s.step = Step::SignEscape;
					break;
				}
				StartSignClick(s, *sky, Step::SignSkyCheck);
				break;
			}

			case Step::SignClick:
			{
				// One phase a frame (what is queued now reaches the tools on the next frame): move, press, let go
				switch (s.signPhase++)
				{
					case 0:
						UI::SetScriptedMouse(s.signClick, false);
						break;
					case 1:
						UI::SetScriptedMouse(s.signClick, true);
						break;
					case 2:
						UI::SetScriptedMouse(s.signClick, false);
						break;
					default:
						UI::SetScriptedMouse(std::nullopt);
						s.wait = 20;	// What a click that reached the picking would select comes back within this
						s.step = s.signNext;
						break;
				}
				break;
			}

			case Step::SignSkyCheck:
			{
				Check(SignCount() == s.signsAtClick && EditorHistory::GetRevision() == s.signHistory,
					"signs: a click in the sky adds nothing");
				Check(SignPlacement::IsArmed() && !SignPlacement::GetHint().empty() &&
					EditorTools::GetHint() == SignPlacement::GetHint(), "signs: ... keeps the hint and stays armed");
				Check(EditorSelection::GetRevision() == s.signSelection && !EditorTools::IsBusy() &&
					EditorSelection::IsSelected(Target::ForElement(AirportElementKind::Sign, s.signIndex)),
					"signs: ... and reaches no other tool (no pick, no box: the selection stays)");
				if (s.signTilted && s.signRig)
				{
					EditorCamera::SetRig(*s.signRig);	// Back to the view of the ground
					s.wait = 30;
				}
				s.step = Step::SignGround;
				break;
			}

			case Step::SignGround:
			{
				// (f) Still armed, a click on the ground adds the armed sign where it met the ground, facing the way
				// the camera looks, as one undo step; the placement disarms and the new sign is selected
				Check(SignPlacement::IsArmed(), "signs: the placement is still armed for a click on the ground");
				const ImVec2 at = Pixel(ImVec2(view.imageMin.x + view.imageSize.x * 0.5f + 60.0f,
					view.imageMin.y + view.imageSize.y * 0.5f));
				const bool ground = view.RayToGround(at, s.signHit);
				Check(ground, "signs: the point clicked is on the ground");
				if (!ground)
				{
					s.step = Step::SignEscape;
					break;
				}
				StartSignClick(s, at, Step::SignGroundCheck);
				break;
			}

			case Step::SignGroundCheck:
			{
				const XPlane::AptSign *sign = SignCount() == s.signsAtClick + 1 ?
					FindSign(static_cast<uint32_t>(s.signsAtClick)) : nullptr;
				Check(sign != nullptr, "signs: a click on the ground adds one sign");
				if (sign)
				{
					Check(sign->text == SIGN_CLICKED && sign->size == 1,
						"signs: ... the armed one (its text and size)");
					const double offset = SignOffset(*sign, s.signHit);
					Check(offset < 0.1, std::format("signs: ... where the click met the ground ({:.4f} m off)",
						offset));
					const double cameraHeading = CameraHeading(view);
					Check(HeadingError(sign->heading, cameraHeading) < 0.01, std::format("signs: ... facing the way "
						"the camera looks (heading {:.2f}, the camera's {:.2f})", sign->heading, cameraHeading));
				}
				Check(EditorHistory::GetRevision() != s.signHistory && EditorHistory::GetUndoLabel() == "Add sign",
					"signs: ... as one undo step");
				Check(!SignPlacement::IsArmed() && !EditorTools::IsBusy(),
					"signs: one sign per arm: the placement disarms");
				s.signFrames = 0;
				s.step = sign ? Step::SignGroundSelected : Step::SignEscape;
				break;
			}

			case Step::SignGroundSelected:
			{
				const Target clicked = Target::ForElement(AirportElementKind::Sign,
					static_cast<uint32_t>(s.signsAtClick));
				const bool selected = EditorSelection::Get().size() == 1 && EditorSelection::IsSelected(clicked);
				if (!selected && ++s.signFrames < 600)
					break;
				Check(selected, "signs: the clicked sign becomes the selection, and nothing else");
				Check(EditorHistory::Undo() && SignCount() == s.signsAtClick,
					"signs: Undo takes the clicked sign away");
				s.wait = 5;
				s.step = Step::SignEscape;
				break;
			}

			case Step::SignEscape:
			{
				// Esc cancels an armed placement and nothing else (the selection stays); the next one deselects as
				// before
				const Target sign = Target::ForElement(AirportElementKind::Sign, s.signIndex);
				EditorSelection::Select(context, sign);
				SignPlacement::Arm(SIGN_CLICKED, 1);
				const uint64_t revision = EditorSelection::GetRevision();
				EditorTools::Escape(context);
				Check(!SignPlacement::IsArmed() && EditorSelection::GetRevision() == revision &&
					EditorSelection::IsSelected(sign), "signs: Esc cancels the placement and keeps the selection");
				EditorTools::Escape(context);
				Check(EditorSelection::IsEmpty(), "signs: the next Esc clears the selection, as without a placement");
				s.step = Step::SignUpdate;
				break;
			}

			case Step::SignUpdate:
			{
				// (d) Update selected sign: the new text and size into the selected sign (position and heading kept) as
				// one undo step; writing what it holds already records nothing; text X-Plane can't read is refused
				const XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				const XPlane::AptSign *before = FindSign(s.signIndex);
				Check(before != nullptr, "signs: the added sign is there to update");
				if (!airport || !before)
				{
					s.step = Step::SignEnd;
					break;
				}
				const XPlane::AptSign old = *before;
				EditorSelection::Select(context, Target::ForElement(AirportElementKind::Sign, s.signIndex));
				s.signRow = AirportEdit::Capture(airport->airport, AirportElementKind::Sign, s.signIndex);
				s.signEntity = XPlane::SceneAirports::FindEntity(AirportElementKind::Sign, s.signIndex);
				s.signHistory = EditorHistory::GetRevision();
				const bool updated = SignPlacement::UpdateSign(s.signIndex, SIGN_UPDATED, 3);
				const XPlane::AptSign *after = FindSign(s.signIndex);
				Check(updated && after && after->text == SIGN_UPDATED && after->size == 3,
					"signs: Update selected sign writes the new text and size");
				Check(after && after->latitude == old.latitude && after->longitude == old.longitude &&
					after->heading == old.heading, "signs: ... and keeps its position and heading");
				Check(EditorHistory::GetRevision() != s.signHistory && EditorHistory::GetUndoLabel() == "Edit sign",
					"signs: ... as one undo step, \"Edit sign\"");
				const uint64_t revision = EditorHistory::GetRevision();
				Check(!SignPlacement::UpdateSign(s.signIndex, SIGN_UPDATED, 3) &&
					EditorHistory::GetRevision() == revision,
					"signs: writing what the sign holds already records nothing");
				// The same glyphs spelled another way: the sign shows this already, its text isn't respelled
				const bool respelled = SignPlacement::ShowsAlready(s.signIndex, SIGN_RESPELLED, 3) &&
					!SignPlacement::UpdateSign(s.signIndex, SIGN_RESPELLED, 3);
				const XPlane::AptSign *spelled = FindSign(s.signIndex);
				Check(respelled && EditorHistory::GetRevision() == revision && spelled &&
					spelled->text == SIGN_UPDATED, "signs: ... nor does the same sign spelled another way (its text "
					"stays as it is)");
				const size_t count = SignCount();
				const bool refused = !SignPlacement::UpdateSign(s.signIndex, "{@Q}A", 3) &&
					!SignPlacement::AddSign(context, old.latitude, old.longitude, 0.0f, "{@Q}A", 2);
				const XPlane::AptSign *kept = FindSign(s.signIndex);
				Check(refused && SignCount() == count && EditorHistory::GetRevision() == revision && kept &&
					kept->text == SIGN_UPDATED, "signs: text X-Plane can't read is neither written nor added");
				s.signFrames = 0;
				s.signPhase = 0;
				s.step = Step::SignUpdateCheck;
				break;
			}

			case Step::SignUpdateCheck:
			{
				// The row is rebuilt with its new text (a new entity named after it); Undo puts the old row back bit
				// for bit (drawn again), Redo the new one, and the last Undo leaves the sign as it was added
				const uint64_t entity = XPlane::SceneAirports::FindEntity(AirportElementKind::Sign, s.signIndex);
				const auto drawnAs = [entity](const char *text)
				{
					const entt::entity handle = EditorScene::FindHandle(entity);
					return handle != entt::null && EditorScene::GetName(handle) == std::string("Sign ") + text;
				};
				const char *expected = s.signPhase == 0 ? SIGN_UPDATED : SIGN_ADDED;
				const bool rebuilt = entity != 0 && entity != s.signEntity && drawnAs(expected);
				if (!rebuilt && ++s.signFrames < 600)
					break;
				if (s.signPhase == 0)
				{
					Check(rebuilt, std::format("signs: the scene rebuilds the sign with its new text ({} frame(s) "
						"later)", s.signFrames + 1));
					const bool undone = EditorHistory::Undo();
					const XPlane::AptSign *sign = FindSign(s.signIndex);
					const XPlane::AptSign *old = std::get_if<XPlane::AptSign>(&s.signRow);
					Check(undone && sign && old && SameSign(*sign, *old),
						"signs: Undo puts the old sign back bit for bit");
					s.signEntity = entity;
					s.signFrames = 0;
					s.signPhase = 1;
					break;
				}
				Check(rebuilt, "signs: ... and the scene draws it as it was");
				const bool redone = EditorHistory::Redo();
				const XPlane::AptSign *sign = FindSign(s.signIndex);
				Check(redone && sign && sign->text == SIGN_UPDATED && sign->size == 3,
					"signs: Redo writes the update again");
				const bool undone = EditorHistory::Undo();
				sign = FindSign(s.signIndex);
				Check(undone && sign && SameSign(*sign, s.signAdded), "signs: ... and Undo takes it back again");
				s.wait = 5;
				s.signPhase = 0;
				s.step = Step::SignSource;
				break;
			}

			case Step::SignSource:
			{
				// The SIGN EDITOR's source sign is known by what its row holds (SignPlacement::FollowSource): an edit
				// of that row elsewhere is followed; deleting or restoring other rows finds it again at its new index
				// and never takes the sign now at its old index for it (the working sign keeps its text); deleting it
				// drops it. One phase a frame, the scene's undo list left as it was.
				using SignPlacement::SourceChange;
				const XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				if (!airport)
				{
					s.step = Step::SignEnd;
					break;
				}
				switch (s.signPhase++)
				{
					case 0:
					{
						std::optional<SignPlacement::SignSource> source = SignPlacement::RememberSign(s.signIndex);
						const SourceChange same = source ? SignPlacement::FollowSource(*source) : SourceChange::Gone;
						Check(same == SourceChange::Same, std::format("signs: a source sign is found where it was ({})",
							SourceChangeName(same)));
						if (!source)
							break;
						const bool updated = SignPlacement::UpdateSign(s.signIndex, SIGN_UPDATED, 3);
						const SourceChange edited = SignPlacement::FollowSource(*source);
						Check(updated && edited == SourceChange::Edited && source->index == s.signIndex &&
							source->row.text == SIGN_UPDATED && source->row.size == 3, std::format("signs: an edit of "
							"the source's row elsewhere is followed as that row, edited ({})",
							SourceChangeName(edited)));
						const bool undone = EditorHistory::Undo();
						const SourceChange back = SignPlacement::FollowSource(*source);
						Check(undone && back == SourceChange::Edited && source->row.text == SIGN_ADDED &&
							source->row.size == 2, std::format("signs: ... and so is its undo ({})",
							SourceChangeName(back)));
						s.wait = 5;
						break;
					}
					case 1:
					{
						// An airport sign with one below and one above it: the sign below goes, through Del
						Check(s.signsBefore >= 3, "signs: the airport has signs around a source to delete");
						if (s.signsBefore < 3)
						{
							s.step = Step::SignLocks;
							break;
						}
						s.signSource = SignPlacement::RememberSign(1);
						s.signLower = airport->airport.signs[0];
						s.signsAtSource = SignCount();
						const XPlane::AptSign source = s.signSource->row;
						EditorSelection::Select(context, Target::ForElement(AirportElementKind::Sign, 0));
						const bool deleted = EditorTools::DeleteSelection(context);
						Check(deleted && SignCount() == s.signsAtSource - 1 &&
							EditorHistory::GetUndoLabel().starts_with("Delete"),
							"signs: Del deletes the sign below the source, one undo step");
						const SourceChange change = SignPlacement::FollowSource(*s.signSource);
						Check(change == SourceChange::Shifted && s.signSource->index == 0 &&
							SameSign(s.signSource->row, source), std::format("signs: ... and the source is found again "
							"one row down, as it was: the working sign keeps its text ({})", SourceChangeName(change)));
						const XPlane::AptSign *atOld = FindSign(1);
						Check(atOld && !SameSign(*atOld, source), "signs: ... while its old row holds another sign "
							"(the one the index alone would have followed)");
						s.wait = 5;
						break;
					}
					case 2:
					{
						// The source itself goes: dropped, the sign now at its row not taken for it (a sign with the
						// same text and size there would count as it, moved: the working sign's text is the same then)
						const SignPlacement::SignSource kept = *s.signSource;
						EditorSelection::Select(context, Target::ForElement(AirportElementKind::Sign, kept.index));
						const bool deleted = EditorTools::DeleteSelection(context);
						SignPlacement::SignSource source = kept;
						const SourceChange change = SignPlacement::FollowSource(source);
						const XPlane::AptSign *now = FindSign(kept.index);
						const bool lookAlike = now && now->text == kept.row.text && now->size == kept.row.size;
						const bool dropped = change == SourceChange::Gone ||
							(change == SourceChange::Moved && lookAlike);
						Check(deleted && SignCount() == s.signsAtSource - 2 && dropped, std::format("signs: deleting "
							"the source drops it; the sign now at its row isn't taken for it ({})",
							SourceChangeName(change)));
						s.wait = 5;
						break;
					}
					default:
					{
						// Undone, the source is back where it was found, then one row up again with the sign below it
						const bool undoSource = EditorHistory::Undo();
						const SourceChange back = SignPlacement::FollowSource(*s.signSource);
						Check(undoSource && back == SourceChange::Same && s.signSource->index == 0,
							std::format("signs: undoing that delete brings the source back ({})",
							SourceChangeName(back)));
						const bool undoLower = EditorHistory::Undo();
						const SourceChange up = SignPlacement::FollowSource(*s.signSource);
						const XPlane::AptSign *lower = FindSign(0);
						Check(undoLower && up == SourceChange::Shifted && s.signSource->index == 1 &&
							SignCount() == s.signsAtSource && lower && SameSign(*lower, s.signLower),
							std::format("signs: undoing the first delete puts the sign below back and finds the source "
							"one row up ({})", SourceChangeName(up)));
						Check(EditorHistory::GetUndoLabel() == "Add sign",
							"signs: ... and the scene's undo list is as it was");

						// A placement is taken as the SIGN EDITOR's source only while its row holds what was placed
						SignPlacement::PlacedSign placed{ airport, airport->airport.id, s.signIndex, SIGN_ADDED, 2 };
						const bool own = SignPlacement::IsPlacedRow(placed);
						placed.index = 1;
						Check(own && !SignPlacement::IsPlacedRow(placed),
							"signs: a placed sign is adopted only while its row holds what was placed");
						s.signSource.reset();
						EditorSelection::Clear(context);
						s.wait = 5;
						s.step = Step::SignLocks;
						break;
					}
				}
				break;
			}

			case Step::SignLocks:
			{
				// Locked things are left alone (issue 104): Update selected sign doesn't write into a locked sign, and
				// no sign is placed while the airport is locked. Each lock is undone again.
				const XPlane::AptSign *found = FindSign(s.signIndex);
				Check(found != nullptr, "signs: the added sign is there to lock");
				if (!found)
				{
					s.step = Step::SignEnd;
					break;
				}
				const XPlane::AptSign old = *found;
				const Target sign = Target::ForElement(AirportElementKind::Sign, s.signIndex);
				EditorVisibility::SetLocked(context, { sign }, true);
				uint64_t revision = EditorHistory::GetRevision();
				std::string why;
				const bool readOnly = SignPlacement::IsSignReadOnly(s.signIndex, &why) && !why.empty();
				const bool refused = !SignPlacement::UpdateSign(s.signIndex, SIGN_UPDATED, 3);
				const XPlane::AptSign *kept = FindSign(s.signIndex);
				Check(readOnly && refused && kept && SameSign(*kept, old) && EditorHistory::GetRevision() == revision,
					"signs: Update selected sign refuses a locked sign, which stays as it was");
				Check(EditorHistory::Undo() && !SignPlacement::IsSignReadOnly(s.signIndex),
					"signs: ... unlocked again (Undo)");

				const uint64_t root = XPlane::SceneAirports::GetRootId();
				EditorVisibility::SetLocked(context, { EditorVisibility::ForEntity(root) }, true);
				revision = EditorHistory::GetRevision();
				const size_t count = SignCount();
				std::string airportWhy;
				const bool locked = root != 0 && SignPlacement::IsAirportLocked(&airportWhy) && !airportWhy.empty();
				const bool notAdded = !SignPlacement::AddSign(context, old.latitude, old.longitude, 0.0f, SIGN_CLICKED,
					1);
				Check(locked && notAdded && SignCount() == count && EditorHistory::GetRevision() == revision,
					"signs: no sign is added while the airport is locked (Place in scene is off)");
				Check(EditorHistory::Undo() && !SignPlacement::IsAirportLocked(), "signs: ... unlocked again (Undo)");
				s.wait = 5;
				s.kitPhase = 0;
				s.step = Step::SignKit;
				break;
			}

			case Step::SignKit:
			{
				// Signs drawn with a sign kit (issue 116 part 4): the airport's default kit (--sign-kit), else a
				// made-up one written for the checks and set as the airport's default in memory. The sign the checks
				// added is drawn as the kit's merged object plus supports, mapped back to its row; moving and turning
				// it moves them without a rebuild; its text edit rebuilds only it; a sign the kit can't show is the
				// invalid marker; hide, lock and isolate (the sign's, the Signs group's) reach the objects; then the
				// kits are put back.
				using XPlane::SceneAirports;
				using XPlane::SignKitPlacement;
				using XPlane::XPlaneObjectComponent;
				XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				const Target target = Target::ForElement(AirportElementKind::Sign, s.signIndex);
				constexpr int RESTORE = 99;
				constexpr const char *MISSING_KIT = "sedx-selftest-no-such-kit";
				if ((!airport || !SceneAirports::IsLoaded()) && s.kitPhase < RESTORE)
				{
					Check(false, "sign kits: the airport is still open");
					s.kitPhase = RESTORE;
				}
				switch (s.kitPhase)
				{
					case 0:
					{
						const SceneAirports::SignKitSet &current = SceneAirports::GetSignKits();
						s.kitBefore = current;
						const auto given = current.kits.find(current.defaultKit);
						if (given != current.kits.end() && given->second)
						{
							s.kit = given->second;
							s.kitId = current.defaultKit;
							EDITOR_INFO_TAG(LOG_TAG, "Sign kit checks with the airport's default kit '{}' ({})",
								s.kitId, VFS::ToUtf8(s.kit->folder));
						}
						else
						{
							s.kitFolder = std::filesystem::temp_directory_path() / std::format(
								"sedx-selftest-sign-kit-{}",
								std::chrono::steady_clock::now().time_since_epoch().count());
							std::string error;
							const bool written = WriteSelfTestKit(s.kitFolder, error);
							XPlane::SignKitLoadResult loaded;
							if (written)
								loaded = XPlane::LoadSignKit(s.kitFolder);
							if (written && !loaded.kit && !loaded.errors.empty())
								error = loaded.errors.front();
							Check(written && loaded.kit.has_value(), std::format("sign kits: a made-up kit is written "
								"and loads{}", error.empty() ? std::string() : " (" + error + ")"));
							if (!loaded.kit)
							{
								s.kitPhase = RESTORE;
								break;
							}
							s.kit = std::make_shared<const XPlane::SignKit>(*loaded.kit);
							s.kitId = s.kit->id;
							SceneAirports::SignKitSet kits;
							kits.kits[s.kitId] = s.kit;
							kits.defaultKit = s.kitId;
							const bool changed = SceneAirports::SetSignKits(kits, airport);
							Check(changed && SceneAirports::GetSignKits().defaultKit == s.kitId, "sign kits: the kit "
								"becomes the airport's default kit (in memory), the signs drawn again");
						}
						s.kitFrames = 0;
						s.kitPhase = 1;
						break;
					}

					case 1:
					{
						// Drawn with the kit, once the merged sign has loaded (in the background)
						const XPlane::AptSign *sign = FindSign(s.signIndex);
						const KitSignObjects objects = FindKitSignObjects(s.signIndex);
						const XPlaneObjectComponent *merged =
							objects.sign ? XPlane::SceneObjects::FindObject(objects.sign) : nullptr;
						const bool settled = merged && merged->asset && merged->loaded &&
							(merged->asset->IsReady() || merged->asset->HasFailed());
						if (!settled && ++s.kitFrames < 900)
							break;
						Check(sign && objects.sign != 0, std::format("sign kits: the sign is drawn as the kit's merged "
							"object ({} frame(s))", s.kitFrames + 1));
						if (!sign || objects.sign == 0)
						{
							s.kitPhase = RESTORE;
							break;
						}
						Check(merged && merged->asset->IsReady() && merged->loaded, std::format("sign kits: ... which "
							"loads{}", merged && merged->asset->HasFailed() ? ": " + merged->asset->GetError() :
							std::string()));
						std::error_code ec;
						const bool inKit = merged &&
							std::filesystem::equivalent(merged->asset->GetPath().parent_path(), s.kit->folder, ec);
						Check(inKit, "sign kits: ... a private OBJ in the kit folder (its textures resolve there)");
						Check(SceneAirports::GetSignKitProblem(s.signIndex).empty(),
							"sign kits: ... and the scene names no problem for it");

						bool mapped = true;
						for (const uint64_t id : objects.all)
						{
							AirportElementKind kind = AirportElementKind::Airport;
							uint32_t index = ~0u;
							mapped &= SceneAirports::FindRowSource(id, kind, index) &&
								kind == AirportElementKind::Sign && index == s.signIndex;
							const std::optional<Target> picked = EditorSelection::FromPick(id);
							mapped &= picked && picked->SameAs(target);
						}
						Check(mapped, std::format("sign kits: its {} object(s) map back to its row (a pick selects the "
							"sign)", objects.all.size()));

						const std::vector<SignKitPlacement> supports = KitSupports(*s.kit, *sign);
						Check(objects.supports.size() == supports.size(), std::format("sign kits: ... {} support(s) as "
							"the kit lays them out ({} placed)", supports.size(), objects.supports.size()));

						// Standing where the sign's own entity is, facing its way (the X-Plane sign's frame); supports
						// at their places along it
						const uint64_t part = SceneAirports::FindEntity(AirportElementKind::Sign, s.signIndex);
						const XPlane::AirportElementComponent *element = SceneAirports::FindElement(part);
						Check(part != 0 && element && element->triangles == 0,
							"sign kits: the sign's own entity stays (selection, framing), with no mesh of its own");
						const xMath::Matrix world = WorldOf(part), object = WorldOf(objects.sign);
						const double off = OffSign(world, object, 0.0f);
						Check(off < 0.01 && TurnError(world, object, false) < 1e-3, std::format("sign kits: the merged "
							"sign stands at the sign and faces its way ({:.4f} m off)", off));
						double worst = 0.0;
						for (size_t i = 0; i < supports.size() && i < objects.supports.size(); ++i)
						{
							const xMath::Matrix post = WorldOf(objects.supports[i]);
							worst = std::max({ worst, OffSign(world, post, supports[i].x),
								TurnError(world, post, supports[i].back) });
						}
						Check(worst < 0.01, std::format("sign kits: the supports stand where the layout puts them "
							"along the sign ({:.4f} m off at worst)", worst));

						// Frame Selection (F) fits it
						ViewFraming::Box box;
						const bool framed = SelectionBounds::AddTarget(target, box) && box.IsValid();
						const ViewFraming::Point center = framed ? box.GetCenter() : ViewFraming::Point{};
						const double frameOff = framed ? std::hypot(center.x - world.m30, center.z - world.m32) : 1e9;
						Check(frameOff < 1.0, std::format("sign kits: Frame Selection frames the kit sign ({:.2f} m "
							"from it)", frameOff));

						// Signs showing the same glyphs (same size and padding) share one object; another kit sign
						// for later
						std::map<std::string, std::vector<uint32_t>> same;
						s.kitOther = ~0u;
						for (uint32_t i = 0; i < SignCount(); ++i)
						{
							const XPlane::AptSign *other = FindSign(i);
							if (!other || i == s.signIndex || FindKitSignObjects(i).sign == 0)
								continue;
							if (s.kitOther == ~0u)
								s.kitOther = i;
							same[std::format("{}\n{}\n{}", other->text, other->size,
								static_cast<int>(other->kitPadding))].push_back(i);
						}
						size_t sharedGroups = 0;
						bool shared = true;
						for (const auto &[key, rows] : same)
						{
							if (rows.size() < 2)
								continue;
							++sharedGroups;
							const auto mergedOf = [](const uint32_t row)
							{
								const XPlaneObjectComponent *found =
									XPlane::SceneObjects::FindObject(FindKitSignObjects(row).sign);
								return found ? found->asset.Get() : nullptr;
							};
							for (size_t i = 1; i < rows.size(); ++i)
								shared &= mergedOf(rows[0]) && mergedOf(rows[0]) == mergedOf(rows[i]);
						}
						if (sharedGroups > 0)
							Check(shared, std::format("sign kits: signs with the same text share one merged object ({} "
								"group(s))", sharedGroups));
						else
							EDITOR_INFO_TAG(LOG_TAG, "Sign kits: no two kit signs read the same (sharing not checked)");
						s.kitPhase = 2;
						break;
					}

					case 2:
					{
						// Moved and turned (PROPERTIES / the gizmo write the row; one undo step): no rebuild
						s.kitRow = AirportEdit::Capture(airport->airport, AirportElementKind::Sign, s.signIndex);
						s.kitObjects = FindKitSignObjects(s.signIndex).all;
						XPlane::AptSign &row = airport->airport.signs[s.signIndex];
						const XPlane::GeoProjection &projection = SceneAirports::GetProjection();
						XPlane::Point2 at = projection.ToLocal(row.latitude, row.longitude);
						at.x += 4.0;
						at.z -= 3.0;
						projection.ToGeo(at, row.latitude, row.longitude);
						row.heading = static_cast<float>(std::fmod(row.heading + 35.0f, 360.0f));
						EditChanges::ChangeSet changes = EditChanges::Begin();
						EditChanges::RowChange &change = changes.rows.emplace_back();
						change.kind = AirportElementKind::Sign;
						change.index = s.signIndex;
						change.before = s.kitRow;
						change.after = AirportEdit::Capture(airport->airport, AirportElementKind::Sign, s.signIndex);
						EditChanges::Publish(changes);
						EditChanges::Record("Move sign", std::move(changes));
						s.wait = 3;
						s.kitPhase = 3;
						break;
					}

					case 3:
					case 4:
					{
						// Moved (3), then undone (4): the same objects at the sign's new place, turned with it
						const bool undone = s.kitPhase == 4;
						const KitSignObjects objects = FindKitSignObjects(s.signIndex);
						const XPlane::AptSign *sign = FindSign(s.signIndex);
						const uint64_t part = SceneAirports::FindEntity(AirportElementKind::Sign, s.signIndex);
						const xMath::Matrix world = WorldOf(part);
						Check(objects.all == s.kitObjects, std::format("sign kits: {} the sign keeps its objects (no "
							"rebuild)", undone ? "undoing the move," : "moved and turned,"));
						const xMath::Matrix merged = WorldOf(objects.sign);
						double worst = OffSign(world, merged, 0.0f) + TurnError(world, merged, false);
						std::vector<SignKitPlacement> supports;
						if (sign)
							supports = KitSupports(*s.kit, *sign);
						for (size_t i = 0; i < supports.size() && i < objects.supports.size(); ++i)
						{
							const xMath::Matrix post = WorldOf(objects.supports[i]);
							worst = std::max({ worst, OffSign(world, post, supports[i].x),
								TurnError(world, post, supports[i].back) });
						}
						// The sign's entity itself is where the row says (the heading as Place gives one: a turn
						// about -Y)
						const XPlane::GeoProjection &projection = SceneAirports::GetProjection();
						const XPlane::Point2 local =
							sign ? projection.ToLocal(sign->latitude, sign->longitude) : XPlane::Point2{};
						const XPlane::Point2 forward = XPlane::HeadingToDirection(sign ? sign->heading : 0.0);
						const double placed = sign ? std::hypot(world.m30 - local.x, world.m32 - local.z) : 1e9;
						const double axis = std::hypot(world.m00 + forward.z, world.m02 - forward.x);
						Check(placed < 0.05 && axis < 1e-3 && worst < 0.01, std::format("sign kits: ... its merged "
							"object and supports follow it, turned with it ({:.4f} m off the row, axis {:.5f}, "
							"objects {:.4f} m off)", placed, axis, worst));
						if (!undone)
						{
							Check(EditorHistory::GetUndoLabel() == "Move sign" && EditorHistory::Undo(),
								"sign kits: Undo the move");
							const XPlane::AptSign *back = FindSign(s.signIndex);
							const XPlane::AptSign *old = std::get_if<XPlane::AptSign>(&s.kitRow);
							Check(back && old && SameSign(*back, *old), "sign kits: ... puts the row back bit for bit");
							s.wait = 3;
							s.kitPhase = 4;
						}
						else
							s.kitPhase = 5;
						break;
					}

					case 5:
					{
						// A text edit rebuilds only that sign: another kit sign keeps its objects
						s.kitObjects = FindKitSignObjects(s.signIndex).all;
						s.kitOtherObjects.clear();
						if (s.kitOther != ~0u)
							s.kitOtherObjects = FindKitSignObjects(s.kitOther).all;
						const bool updated = SignPlacement::UpdateSign(s.signIndex, SIGN_CLICKED, 2);
						Check(updated, "sign kits: the sign's text is edited (Update selected sign)");
						s.kitFrames = 0;
						s.kitPhase = updated ? 6 : RESTORE;
						break;
					}

					case 6:
					case 7:
					{
						const KitSignObjects objects = FindKitSignObjects(s.signIndex);
						const bool rebuilt = objects.sign != 0 && objects.all != s.kitObjects;
						if (!rebuilt && ++s.kitFrames < 600)
							break;
						if (s.kitPhase == 7)
						{
							Check(rebuilt, "sign kits: ... drawn with the kit again");
							s.kitPhase = 20;	// PROPERTIES' kit and padding, then on to the sign the kit can't show
							break;
						}
						Check(rebuilt, std::format("sign kits: an edited kit sign is rebuilt with its new text ({} "
							"frame(s))", s.kitFrames + 1));
						if (s.kitOther != ~0u)
						{
							const std::vector<uint64_t> other = FindKitSignObjects(s.kitOther).all;
							const bool kept = !other.empty() && other == s.kitOtherObjects &&
								std::ranges::all_of(other, [](const uint64_t id)
								{
									return EditorScene::FindHandle(id) != entt::null;
								});
							Check(kept, "sign kits: ... and only it: another kit sign keeps its objects");
						}
						else
							EDITOR_INFO_TAG(LOG_TAG, "Sign kits: no other kit sign (only-that-sign not checked)");
						const bool undone = EditorHistory::GetUndoLabel() == "Edit sign" && EditorHistory::Undo();
						const XPlane::AptSign *sign = FindSign(s.signIndex);
						Check(undone && sign && sign->text == SIGN_ADDED, "sign kits: Undo puts the old text back");
						s.kitObjects = objects.all;
						s.kitFrames = 0;
						s.kitPhase = 7;
						break;
					}

					case 8:
					{
						// A sign the kit can't show: the invalid marker, with the reason
						s.kitUnshowable.clear();
						for (const char *text : { "{@Y}A.B", "{@Y}.", "{@R}A.B", "{@B}1", "{@L}A|B", "{@Y}{r3}",
							"{@Y}{safety}" })
						{
							XPlane::AptSign probe;
							probe.text = text;
							probe.size = 2;
							if (XPlane::ParseSignText(text).IsValid() && !LayoutWithKit(*s.kit, probe).errors.empty())
							{
								s.kitUnshowable = text;
								break;
							}
						}
						const XPlane::AptSign *sign = FindSign(s.signIndex);
						if (s.kitUnshowable.empty() || !sign)
						{
							EDITOR_INFO_TAG(LOG_TAG, "Sign kits: the kit shows every test text (marker not checked)");
							s.kitPhase = 10;
							break;
						}
						s.kitSignsBefore = SignCount();
						const bool added = SignPlacement::AddSign(context, sign->latitude, sign->longitude,
							sign->heading, s.kitUnshowable, 2);
						Check(added && SignCount() == s.kitSignsBefore + 1, std::format("sign kits: a sign the kit "
							"can't show ('{}') is added", s.kitUnshowable));
						s.kitFrames = 0;
						s.kitPhase = added ? 9 : 10;
						break;
					}

					case 9:
					{
						const uint32_t index = static_cast<uint32_t>(s.kitSignsBefore);
						const uint64_t part = SceneAirports::FindEntity(AirportElementKind::Sign, index);
						const XPlane::AirportElementComponent *element =
							part ? SceneAirports::FindElement(part) : nullptr;
						if (!element && ++s.kitFrames < 600)
							break;
						std::vector<uint64_t> objects;
						SceneAirports::FindRowObjects(AirportElementKind::Sign, index, objects);
						const std::string problem = SceneAirports::GetSignKitProblem(index);
						Check(element && element->triangles > 0 && objects.empty(),
							"sign kits: ... drawn as the invalid sign marker, no objects");
						Check(problem.find("kit '" + s.kitId + "'") != std::string::npos,
							std::format("sign kits: ... the scene says why: \"{}\"", problem));
						Check(EditorHistory::GetUndoLabel() == "Add sign" && EditorHistory::Undo() &&
							SignCount() == s.kitSignsBefore, "sign kits: ... and Undo takes it away");
						s.wait = 5;
						s.kitPhase = 10;
						break;
					}

					case 10:
						// Hide the sign: its objects are hidden with it
						s.kitObjects = FindKitSignObjects(s.signIndex).all;
						EditorVisibility::SetHidden(context, { target }, true);
						Check(EditorVisibility::IsHidden(target), "sign kits: the kit sign is hidden");
						s.wait = 3;
						s.kitPhase = 11;
						break;

					case 11:
						Check(AllHidden(s.kitObjects), std::format("sign kits: ... its {} object(s) with it",
							s.kitObjects.size()));
						Check(EditorHistory::Undo() && !EditorVisibility::IsHidden(target),
							"sign kits: ... shown again (Undo)");
						s.wait = 3;
						s.kitPhase = 12;
						break;

					case 12:
						// Locked: its objects are locked with it (picks and tools leave them alone)
						Check(NoneHidden(s.kitObjects), "sign kits: ... its objects shown again");
						EditorVisibility::SetLocked(context, { target }, true);
						s.wait = 2;
						s.kitPhase = 13;
						break;

					case 13:
					{
						const bool locked = !s.kitObjects.empty() && std::ranges::all_of(s.kitObjects,
							[](const uint64_t id) { return EditorVisibility::IsEntityLocked(id); });
						Check(locked && EditorSelection::IsReadOnly(target),
							"sign kits: a locked kit sign's objects are locked");
						Check(EditorHistory::Undo(), "sign kits: ... and Undo unlocks it");
						s.wait = 2;		// The visibility module updates its locked entities on its next tick
						s.kitPhase = 14;
						break;
					}

					case 14:
					{
						const bool unlocked = !EditorVisibility::IsLocked(target) && std::ranges::none_of(s.kitObjects,
							[](const uint64_t id) { return EditorVisibility::IsEntityLocked(id); });
						Check(unlocked, "sign kits: ... the sign and its objects unlocked");
						// The Signs group hidden: the objects under it too
						const entt::entity part =
							EditorScene::FindHandle(SceneAirports::FindEntity(AirportElementKind::Sign, s.signIndex));
						const RelationshipComponent *relation =
							part != entt::null ? EditorScene::TryGet<RelationshipComponent>(part) : nullptr;
						const uint64_t group = relation ? static_cast<uint64_t>(relation->pParentHandle) : 0;
						const XPlane::AirportElementComponent *groupElement = SceneAirports::FindElement(group);
						Check(groupElement && groupElement->kind == AirportElementKind::Group,
							"sign kits: the Signs group is found");
						if (groupElement)
						{
							EditorVisibility::SetHidden(context, { EditorVisibility::ForEntity(group) }, true);
							s.wait = 3;
							s.kitPhase = 15;
						}
						else
							s.kitPhase = RESTORE;
						break;
					}

					case 15:
						Check(AllHidden(s.kitObjects), "sign kits: hiding the Signs group hides the sign's objects");
						Check(EditorHistory::Undo(), "sign kits: ... shown again (Undo)");
						s.wait = 3;
						s.kitPhase = 16;
						break;

					case 16:
						Check(NoneHidden(s.kitObjects), "sign kits: ... the objects shown again");
						// Isolated: the sign keeps its objects, another kit sign's go
						s.kitOtherObjects.clear();
						if (s.kitOther != ~0u)
							s.kitOtherObjects = FindKitSignObjects(s.kitOther).all;
						EditorSelection::Select(context, target);
						EditorVisibility::Isolate(context);
						Check(EditorVisibility::IsIsolating(), "sign kits: the kit sign is isolated");
						s.wait = 3;
						s.kitPhase = 17;
						break;

					case 17:
						Check(NoneHidden(s.kitObjects) && (s.kitOtherObjects.empty() || AllHidden(s.kitOtherObjects)),
							"sign kits: ... its objects stay shown, another kit sign's are hidden");
						EditorVisibility::ExitIsolation();
						EditorSelection::Clear(context);
						s.wait = 3;
						s.kitPhase = 18;
						break;

					case 18:
						Check(!EditorVisibility::IsIsolating() && NoneHidden(s.kitObjects) &&
							NoneHidden(s.kitOtherObjects), "sign kits: ... and everything shows again after it");
						s.kitPhase = 30;	// The project's SIGN KITS, when a project is open
						break;

					case 20:
					{
						// PROPERTIES: the sign's padding (SignPlacement::SetSignKit, what its Padding combo calls) is
						// one undo step that rebuilds only that sign
						const XPlane::AptSign *sign = FindSign(s.signIndex);
						if (!sign)
						{
							Check(false, "sign kits (PROPERTIES): the sign is there");
							s.kitPhase = RESTORE;
							break;
						}
						s.kitRow = AirportEdit::Capture(airport->airport, AirportElementKind::Sign, s.signIndex);
						s.kitObjects = FindKitSignObjects(s.signIndex).all;
						s.kitOtherObjects.clear();
						if (s.kitOther != ~0u)
							s.kitOtherObjects = FindKitSignObjects(s.kitOther).all;
						s.kitHistory = EditorHistory::GetRevision();
						const bool unchanged = !SignPlacement::SetSignKit(s.signIndex, sign->kit, sign->kitPadding);
						Check(unchanged && EditorHistory::GetRevision() == s.kitHistory, "sign kits (PROPERTIES): the "
							"sign's own kit and padding chosen again change nothing (no undo step)");
						const XPlane::AptSignKitPadding padding = sign->kitPadding == XPlane::AptSignKitPadding::Start ?
							XPlane::AptSignKitPadding::End : XPlane::AptSignKitPadding::Start;
						const std::string kit = sign->kit;
						const bool edited = SignPlacement::SetSignKit(s.signIndex, kit, padding);
						sign = FindSign(s.signIndex);
						Check(edited && sign && sign->kitPadding == padding && sign->kit == kit &&
							EditorHistory::GetRevision() == s.kitHistory + 1 &&
							EditorHistory::GetUndoLabel() == "Edit sign padding", std::format("sign kits (PROPERTIES): "
							"Padding {} is one undo step (\"Edit sign padding\")",
							padding == XPlane::AptSignKitPadding::Start ? "Start" : "End"));
						s.kitFrames = 0;
						s.kitPhase = edited ? 21 : RESTORE;
						break;
					}

					case 21:
					case 22:
					case 24:
					case 26:
					{
						// 21: rebuilt with the new padding (only it); 22, 24, 26: drawn with the kit again after an
						// Undo
						const KitSignObjects objects = FindKitSignObjects(s.signIndex);
						const bool rebuilt = objects.sign != 0 && objects.all != s.kitObjects;
						if (!rebuilt && ++s.kitFrames < 600)
							break;
						const bool undone = s.kitPhase != 21;
						Check(rebuilt, std::format("sign kits (PROPERTIES): {} ({} frame(s))", undone ?
							"after the Undo, the sign is drawn with its kit again" : "the sign is rebuilt with its new "
							"padding", s.kitFrames + 1));
						if (s.kitOther != ~0u)
						{
							const std::vector<uint64_t> other = FindKitSignObjects(s.kitOther).all;
							const bool kept = !other.empty() && other == s.kitOtherObjects &&
								std::ranges::all_of(other, [](const uint64_t id)
								{
									return EditorScene::FindHandle(id) != entt::null;
								});
							Check(kept, "sign kits (PROPERTIES): ... and only it: another kit sign keeps its objects");
						}
						s.kitObjects = objects.all;
						s.kitFrames = 0;
						if (s.kitPhase == 21)
						{
							const bool undo = EditorHistory::GetUndoLabel() == "Edit sign padding" &&
								EditorHistory::Undo();
							const XPlane::AptSign *sign = FindSign(s.signIndex);
							const XPlane::AptSign *old = std::get_if<XPlane::AptSign>(&s.kitRow);
							Check(undo && sign && old && SameSign(*sign, *old), "sign kits (PROPERTIES): Undo puts the "
								"padding back, the row bit for bit");
							s.kitPhase = 22;
							break;
						}
						if (s.kitPhase == 26)
						{
							s.kitPhase = 8;
							break;
						}
						// 22: X-Plane's own sign; 24: a kit the project doesn't list
						const XPlane::AptSign *sign = FindSign(s.signIndex);
						const std::string kit =
							s.kitPhase == 22 ? std::string(XPlane::XPLANE_SIGN_KIT_ID) : MISSING_KIT;
						s.kitHistory = EditorHistory::GetRevision();
						const bool edited = sign && SignPlacement::SetSignKit(s.signIndex, kit, sign->kitPadding);
						Check(edited && EditorHistory::GetRevision() == s.kitHistory + 1 &&
							EditorHistory::GetUndoLabel() == "Edit sign kit", std::format("sign kits (PROPERTIES): "
							"Sign kit '{}' is one undo step (\"Edit sign kit\")", kit));
						s.kitPhase = edited ? s.kitPhase + 1 : RESTORE;
						break;
					}

					case 23:
					case 25:
					{
						// 23: drawn as X-Plane's sign (its own mesh, no objects); 25: the invalid marker, with the
						// reason
						const bool xplane = s.kitPhase == 23;
						const uint64_t part = SceneAirports::FindEntity(AirportElementKind::Sign, s.signIndex);
						const XPlane::AirportElementComponent *element =
							part ? SceneAirports::FindElement(part) : nullptr;
						std::vector<uint64_t> objects;
						SceneAirports::FindRowObjects(AirportElementKind::Sign, s.signIndex, objects);
						const bool redrawn = element && element->triangles > 0 && objects.empty();
						if (!redrawn && ++s.kitFrames < 600)
							break;
						const std::string problem = SceneAirports::GetSignKitProblem(s.signIndex);
						if (xplane)
						{
							Check(redrawn && problem.empty(), std::format("sign kits (PROPERTIES): with Sign kit "
								"X-Plane the sign is X-Plane's own (a mesh of its own, no kit objects; {} frame(s))",
								s.kitFrames + 1));
						}
						else
						{
							Check(redrawn && problem.find(MISSING_KIT) != std::string::npos, std::format("sign kits "
								"(PROPERTIES): a kit that isn't there draws the invalid sign marker, saying why: "
								"\"{}\"", problem));
						}
						if (s.kitOther != ~0u)
						{
							Check(FindKitSignObjects(s.kitOther).all == s.kitOtherObjects,
								"sign kits (PROPERTIES): ... another kit sign keeps its objects");
						}
						const bool undo = EditorHistory::GetUndoLabel() == "Edit sign kit" && EditorHistory::Undo();
						const XPlane::AptSign *sign = FindSign(s.signIndex);
						const XPlane::AptSign *old = std::get_if<XPlane::AptSign>(&s.kitRow);
						Check(undo && sign && old && SameSign(*sign, *old), "sign kits (PROPERTIES): Undo puts the "
							"sign's kit back, the row bit for bit");
						s.kitObjects.clear();
						s.kitFrames = 0;
						s.kitPhase = xplane ? 24 : 26;
						break;
					}

					case 30:
					{
						// The PROJECT panel's SIGN KITS through the functions it calls (a project with a file only;
						// without one the import path is checked by ProjectFormatTests)
						const ProjectFile::ProjectDocument *document = EditorProjects::GetDocument();
						if (!document || !document->HasFile())
						{
							EDITOR_INFO_TAG(LOG_TAG, "Sign kits: no saved project open, so importing kits isn't "
								"checked here (ProjectFormatTests check CheckSignKitImport and CopySignKitFolder)");
							s.kitPhase = 40;
							break;
						}
						CheckProjectSignKits();
						s.wait = 5;
						s.kitPhase = 40;
						break;
					}

					case 40:
					{
						// The SIGN EDITOR's kit choice, Place / Update with a kit and its preview, without its UI
						if (s.kit)
							CheckSignEditorKits(context, *s.kit, s.kitId, s.signIndex);
						s.wait = 5;
						s.kitPhase = RESTORE;
						break;
					}

					default:
					{
						// The kits as they were: a made-up kit's signs are X-Plane's again, its folder removed
						if (!s.kitFolder.empty())
						{
							if (airport && s.kitBefore)
							{
								SceneAirports::SetSignKits(*s.kitBefore, airport);
								Check(FindKitSignObjects(s.signIndex).all.empty() &&
									SceneAirports::GetSignKits() == *s.kitBefore,
									"sign kits: the kits are put back (the sign drawn without one)");
							}
							std::error_code ec;
							std::filesystem::remove_all(s.kitFolder, ec);
							s.kitFolder.clear();
						}
						s.kit.reset();
						s.kitBefore.reset();
						s.wait = 5;
						s.step = Step::SignEnd;
						break;
					}
				}
				break;
			}

			case Step::SignEnd:
			{
				// What the checks added goes: the airport has its signs as before
				SignPlacement::Cancel();
				UI::SetScriptedMouse(std::nullopt);
				if (SignCount() == s.signsBefore + 1 && EditorHistory::GetUndoLabel() == "Add sign")
					EditorHistory::Undo();
				Check(SignCount() == s.signsBefore, "signs: the airport has its signs as before the checks");
				EditorSelection::Clear(context);
				if (s.signRig)
					EditorCamera::SetRig(*s.signRig);
				s.wait = 10;
				s.step = Step::Finish;
				break;
			}

			case Step::Traffic:
			{
				// Aircraft that land, taxi, park and leave (TrafficPlayer): clicked, edited under while they move, and
				// taken back in time. The ramp start that is moved goes back with an undo
				constexpr double TIME = 900.0;		// Of the run: some come and some go by then
				XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				const XPlane::TrafficPlayback &playback = TrafficPlayer::GetPlayback();
				const ProjectFile::ProjectDocument *project = EditorProjects::GetDocument();
				const size_t items = project ? project->GetProject().CountItems() : 0;
				if (!airport || TrafficPlayer::HasRun() != (s.trafficPhase > 0))
				{
					if (s.trafficPhase > 0)
						Check(false, "traffic: the run and its airport stay while it is checked");
					s.step = Step::Finish;
					break;
				}
				switch (s.trafficPhase)
				{
					case 0:
					{
						ViewportCamera::Rig rig;
						if (EditorCamera::GetRig(rig))
							s.trafficRig = rig;
						s.trafficScenario = TrafficPlayer::GetScenario();
						s.trafficOptions = TrafficPlayer::GetOptions();
						s.trafficSpeed = playback.GetSpeed();
						s.trafficItems = items;
						s.trafficPicked = EditorTraffic::GetSelectedAirline();
						s.trafficOverlays = EditorTraffic::GetOverlays();
						EditorTraffic::GetOverlays().airlines = EditorTraffic::GetOverlays().oneAirline = false;	// Every aircraft shows
						TrafficPlayer::GetScenario() = {};
						TrafficPlayer::GetScenario().arrivalsPerHour = TrafficPlayer::GetScenario().departuresPerHour = 20;
						TrafficPlayer::GetOptions() = {};
						EditorSelection::Clear(context);
						TrafficPlayer::SeekTo(TIME);
						s.trafficFrames = 0;
						s.trafficPhase = 1;
						s.wait = 2;
						break;
					}

					case 1:
					{
						if (TrafficPlayer::GetNothingToRun())
						{
							EDITOR_INFO_TAG(LOG_TAG, "Traffic: {} has no taxi routes from a ramp start to a runway, so aircraft aren't checked here", airport->airport.id);
							s.trafficPhase = 9;
							break;
						}
						if (playback.IsWorking() && ++s.trafficFrames < 3000)
							break;
						Check(playback.GetSeconds() == TIME && !TrafficPlayer::GetAircraft().empty(), std::format("traffic: a jump to 15:00 of a run gets there, with {} aircraft",
							TrafficPlayer::GetAircraft().size()));
						s.trafficRun = playback.GetRun().GetFingerprint();
						// One that taxis, seen from above, best
						for (const TrafficPlayer::Shown &shown : TrafficPlayer::GetAircraft())
						{
							const bool taxis = shown.phase == XPlane::TrafficPhase::TaxiOut || shown.phase == XPlane::TrafficPhase::TaxiIn;
							if (s.trafficAircraft == 0 || taxis)
								s.trafficAircraft = shown.id;
							if (taxis)
								break;
						}
						s.trafficFrames = 0;
						s.trafficPhase = 2;
						break;
					}

					case 2:
					{
						// Its model loads
						if (!TrafficModels::IsDrawn(s.trafficAircraft) && ++s.trafficFrames < 900)
							break;
						if (!TrafficModels::IsDrawn(s.trafficAircraft))
							EDITOR_INFO_TAG(LOG_TAG, "Traffic: the library has no model for #{}: its flat shape is checked", s.trafficAircraft);
						TrafficPlayer::Select(s.trafficAircraft);
						TrafficPlayer::Follow(true);
						s.trafficPhase = 3;
						s.wait = 5;
						break;
					}

					case 3:
					{
						// Followed, it is in the middle of the view: let go again, seen from high up, and clicked
						TrafficPlayer::Select(0);
						ViewportCamera::Rig rig;
						if (EditorCamera::GetRig(rig))
						{
							rig.pitch = -1.3;
							EditorCamera::SetRig(rig);
						}
						s.trafficPhase = 4;
						s.wait = 30;
						break;
					}

					case 4:
					{
						const auto shown = std::ranges::find_if(TrafficPlayer::GetAircraft(), [&](const TrafficPlayer::Shown &other) { return other.id == s.trafficAircraft; });
						ViewportCamera::Rig rig;
						ImVec2 at;
						const bool seen = shown != TrafficPlayer::GetAircraft().end() && EditorCamera::GetRig(rig) && view.WorldToScreen(rig.pivot, at);
						Check(seen && std::hypot(rig.pivot.x - shown->position.x, rig.pivot.z - shown->position.z) < 60.0, "traffic: the camera goes to the aircraft it follows");
						s.trafficPhase = seen ? 5 : 6;
						if (seen)
							StartSignClick(s, Pixel(at), Step::Traffic);
						break;
					}

					case 5:
					{
						Check(TrafficPlayer::GetSelected() == s.trafficAircraft, std::format("traffic: a click on #{} picks it (picked #{})", s.trafficAircraft, TrafficPlayer::GetSelected()));
						Check(EditorSelection::IsEmpty(), "traffic: ... and selects nothing of the scenery");
						s.trafficPhase = 40;
						break;
					}

					case 40:
					{
						// The camera that follows it: framing anything else lets go, or it would drag the view away from that
						ViewportCamera::Rig rig;
						if (EditorCamera::GetRig(rig))
							s.trafficView = rig;
						TrafficPlayer::Follow(true);
						Check(EditorTools::FrameSelection() && TrafficPlayer::IsFollowing(), "traffic: F on the aircraft the camera follows goes on following it");
						Check(EditorCamera::FrameAll() && !TrafficPlayer::IsFollowing(), "traffic: ... framing the whole airport lets go of it");
						TrafficPlayer::Follow(true);
						EditorSelection::Select(context, Target::ForElement(AirportElementKind::Startup, 0));
						Check(EditorTools::FrameSelection() && !TrafficPlayer::IsFollowing(), "traffic: ... and so does F on a ramp start");
						EditorSelection::Clear(context);
						TrafficPlayer::Follow(false);
						s.trafficFrames = 0;
						s.trafficPhase = 41;
						break;
					}

					case 41:
					{
						// Back above the aircraft, picked again, and a terrain edit area drawn there
						if (EditorCamera::IsAnimating() && ++s.trafficFrames < 300)
							break;
						if (s.trafficView)
							EditorCamera::SetRig(*s.trafficView);
						TrafficPlayer::Select(s.trafficAircraft);
						s.trafficPhase = 6;
						s.wait = 30;
						if (EditorTerrain::CanDraw())
						{
							EditorTerrain::StartDrawing();
							s.trafficPhase = 42;
						}
						else
							EDITOR_INFO_TAG(LOG_TAG, "Traffic: no project is open, so drawing a terrain edit area over aircraft isn't checked here");
						break;
					}

					case 42:
					case 43:
					{
						ImVec2 at;
						if (!s.trafficView || !view.WorldToScreen(s.trafficView->pivot, at))
						{
							Check(false, "traffic: the aircraft is in view to draw an edit area over it");
							EditorTerrain::Cancel();
							s.trafficPhase = 6;
							break;
						}
						if (s.trafficPhase == 43)
						{
							Check(EditorTerrain::GetMode() == EditorTerrain::Mode::Draw && TrafficOverlay::GetHoveredAircraft() == 0,
								"traffic: an aircraft under the cursor doesn't answer it while an edit area is drawn");
							at.y -= view.imageSize.y * 0.25f;		// The second corner, away from the aircraft
						}
						++s.trafficPhase;
						StartSignClick(s, Pixel(at), Step::Traffic);
						break;
					}

					case 44:
					{
						ViewFraming::Box outline, framed;
						const bool both = EditorTerrain::GetFrameBox(outline) && EditorTools::GetFrameBox(framed);
						const ViewFraming::Point a = outline.GetCenter(), b = framed.GetCenter();
						Check(both && a.x == b.x && a.z == b.z, "traffic: F frames the outline being drawn, not the picked aircraft");
						TrafficPlayer::Follow(true);
						Check(EditorTools::FrameSelection() && !TrafficPlayer::IsFollowing(), "traffic: ... and lets go of the aircraft");
						TrafficPlayer::Follow(false);
						EditorTerrain::Cancel();
						s.trafficFrames = 0;
						s.trafficPhase = 45;
						break;
					}

					case 45:
					{
						if (EditorCamera::IsAnimating() && ++s.trafficFrames < 300)
							break;
						if (s.trafficView)
							EditorCamera::SetRig(*s.trafficView);
						s.trafficPhase = 6;
						s.wait = 5;
						break;
					}

					case 6:
					{
						// Played on, with a ramp start moved meanwhile
						TrafficPlayer::SetSpeed(20.0);
						TrafficPlayer::Play();
						s.trafficSeconds = playback.GetSeconds();
						s.trafficAirport = EditorTraffic::GetAirportRevision();
						s.trafficPhase = 7;
						s.wait = 20;
						break;
					}

					case 7:
					{
						Check(IsTrafficGoingOn(s), "traffic: the run plays");
						s.trafficSeconds = playback.GetSeconds();
						s.trafficRow = AirportEdit::Capture(airport->airport, AirportElementKind::Startup, 0);
						EditorSelection::Select(context, Target::ForElement(AirportElementKind::Startup, 0));
						Check(TransformTool::TransformSelection(4.0, 0.0, 0.0, 1.0), "traffic: a ramp start is moved while aircraft move");
						s.trafficPhase = 8;
						s.wait = 20;
						break;
					}

					case 8:
					{
						Check(EditorTraffic::GetAirportRevision() != s.trafficAirport && IsTrafficGoingOn(s), "traffic: ... and the run goes on at the edited airport");
						s.trafficAirport = EditorTraffic::GetAirportRevision();
						s.trafficSeconds = playback.GetSeconds();
						EditorHistory::Undo();
						double latitude = 0.0, longitude = 0.0;
						const XPlane::AptStartup *before = std::get_if<XPlane::AptStartup>(&s.trafficRow);
						Check(before && AirportEdit::GetPlacement(airport->airport, AirportElementKind::Startup, 0, latitude, longitude) &&
							latitude == before->latitude && longitude == before->longitude, "traffic: undo puts the ramp start back bit for bit");
						s.trafficPhase = 10;
						s.wait = 20;
						break;
					}

					case 10:
					{
						Check(EditorTraffic::GetAirportRevision() != s.trafficAirport && IsTrafficGoingOn(s), "traffic: ... and the run goes on after the undo");
						TrafficPlayer::Pause();
						TrafficPlayer::SeekTo(TIME);
						s.trafficFrames = 0;
						s.trafficPhase = 11;
						s.wait = 2;
						break;
					}

					case 11:
					{
						if (playback.IsWorking() && ++s.trafficFrames < 3000)
							break;
						Check(playback.GetSeconds() == TIME && playback.GetRun().GetFingerprint() == s.trafficRun, "traffic: back at 15:00 everything is as it was before the edits");
						Check(items == s.trafficItems, "traffic: the aircraft on show are no items of the project");
						s.trafficPhase = EditorTraffic::GetAirlines().empty() ? 9 : 12;
						if (s.trafficPhase == 9)
							EDITOR_INFO_TAG(LOG_TAG, "Traffic: no ramp start of {} lists an airline, so airlines aren't checked here", airport->airport.id);
						break;
					}

					case 12:
					{
						// Aircraft fly for the airlines of the ramp starts, and one of them can be shown alone
						const std::vector<XPlane::AptStartup> &startups = airport->airport.startups;
						size_t own = 0, wrong = 0;
						s.trafficAirline.clear();
						for (const XPlane::TrafficAircraft &aircraft : playback.GetRun().GetAircraft())
						{
							if (aircraft.phase != XPlane::TrafficPhase::Parked || aircraft.airline.empty() || aircraft.choice != XPlane::RampChoice::Own)
								continue;
							const std::vector<std::string> codes = XPlane::GetAirlineCodes(startups[static_cast<size_t>(aircraft.rampStart)].airlines);
							++(std::ranges::find(codes, aircraft.airline) != codes.end() ? own : wrong);
							if (s.trafficAirline.empty())
							{
								s.trafficAirline = aircraft.airline;
								s.trafficRamp = static_cast<uint32_t>(aircraft.rampStart);
								s.trafficAircraft = aircraft.id;
							}
						}
						Check(own > 0 && wrong == 0, std::format("traffic: {} aircraft are parked at ramp starts that list their airline, {} at one that doesn't", own, wrong));
						if (s.trafficAirline.empty())
						{
							s.trafficPhase = 9;
							break;
						}
						EditorTraffic::SelectAirline(s.trafficAirline);
						EditorTraffic::GetOverlays().airlines = EditorTraffic::GetOverlays().oneAirline = true;
						// One of another airline that has a way to go stays picked
						for (const XPlane::TrafficAircraft &aircraft : playback.GetRun().GetAircraft())
						{
							if (aircraft.airline != s.trafficAirline && !playback.GetRun().GetWayAhead(aircraft).empty())
								TrafficPlayer::Select(aircraft.id);
						}
						s.trafficPhase = 13;
						s.wait = 5;
						break;
					}

					case 13:
					{
						const std::vector<TrafficPlayer::Shown> &shown = TrafficPlayer::GetAircraft();
						Check(!shown.empty() && std::ranges::all_of(shown, [&](const TrafficPlayer::Shown &aircraft) { return aircraft.airline == s.trafficAirline; }),
							std::format("traffic: only the {} aircraft of {} show when it is picked alone", shown.size(), s.trafficAirline));
						const bool hidden = std::ranges::any_of(TrafficPlayer::GetWaysAhead(), [&](const TrafficPlayer::Way &way)
						{
							const XPlane::TrafficAircraft *aircraft = playback.GetRun().Find(way.aircraft);
							return !aircraft || aircraft->airline != s.trafficAirline;
						});
						Check(!hidden, "traffic: ... and no way of an aircraft that doesn't, though one is picked");
						EditorTraffic::GetOverlays().airlines = EditorTraffic::GetOverlays().oneAirline = false;

						s.trafficRow = AirportEdit::Capture(airport->airport, AirportElementKind::Startup, s.trafficRamp);
						s.trafficProblems = EditorTraffic::GetProblems().size();
						EditorSelection::Select(context, EditorSelection::Target::ForElement(AirportElementKind::Startup, s.trafficRamp));
						s.trafficPhase = 17;
						s.wait = 5;
						break;
					}

					case 17:
					{
						// Its ramp start's airlines are typed over in PROPERTIES, with a code that isn't one
						ImGuiWindow *panel = ImGui::FindWindowByName("PROPERTIES###Properties");
						const ImGuiID grid = panel ? panel->GetID("##AirportElement") : 0;
						const ImGuiTable *table = grid ? ImGui::TableFindByID(grid) : nullptr;
						const bool shown = table && table->LastFrameActive >= ImGui::GetFrameCount() - 1;
						Check(shown, "traffic: PROPERTIES shows the ramp start");
						if (!shown)
						{
							s.trafficPhase = 9;
							break;
						}
						ImGui::ActivateItemByID(ImGui::GetIDWithSeed("##Value", nullptr, ImGui::GetIDWithSeed("Airlines", nullptr, grid)));
						s.trafficPhase = 18;
						s.wait = 3;
						break;
					}

					case 18:
					{
						// A letter at a time: one undo has to take back both
						ImGui::GetIO().AddInputCharactersUTF8("z");
						s.trafficPhase = 26;
						s.wait = 5;
						break;
					}

					case 26:
					{
						ImGui::GetIO().AddInputCharactersUTF8("z");
						s.trafficPhase = 19;
						s.wait = 5;
						break;
					}

					case 19:
					{
						ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
						ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
						s.trafficPhase = 14;
						s.wait = 20;
						break;
					}

					case 14:
					{
						Check(airport->airport.startups[s.trafficRamp].airlines == "zz", "traffic: the ramp start's airlines are typed over in PROPERTIES");
						const bool found = std::ranges::any_of(EditorTraffic::GetProblems(), [&](const XPlane::TrafficProblem &problem)
						{
							return problem.check == XPlane::TrafficCheck::AirlineCode && !problem.points.empty() &&
								std::ranges::any_of(problem.elements, [&](const XPlane::TrafficElement &element) { return element.kind == XPlane::TrafficElement::Kind::RampStart && element.index == s.trafficRamp; });
						});
						Check(found, "traffic: a two-letter airline code at a ramp start is found, with a marker there");
						const XPlane::TrafficAircraft *parked = playback.GetRun().Find(s.trafficAircraft);
						Check(!parked || parked->rampStart != static_cast<int>(s.trafficRamp), std::format("traffic: ... and the {} aircraft there is gone", s.trafficAirline));
						EditorHistory::Undo();
						const XPlane::AptStartup *before = std::get_if<XPlane::AptStartup>(&s.trafficRow);
						Check(before && airport->airport.startups[s.trafficRamp].airlines == before->airlines, "traffic: one undo gives the ramp start its airlines back");
						s.trafficPhase = 20;
						s.wait = 5;
						break;
					}

					case 20:
					{
						// Something else is typed over its airlines, and then they are again
						const ImGuiWindow *panel = ImGui::FindWindowByName("PROPERTIES###Properties");
						const ImGuiID grid = panel ? const_cast<ImGuiWindow *>(panel)->GetID("##AirportElement") : 0;
						ImGui::ActivateItemByID(ImGui::GetIDWithSeed("##Value", nullptr, ImGui::GetIDWithSeed("Airlines", nullptr, grid)));
						s.trafficPhase = 21;
						s.wait = 3;
						break;
					}

					case 21:
					{
						ImGui::GetIO().AddInputCharactersUTF8("q");
						s.trafficPhase = 25;
						s.wait = 5;
						break;
					}

					case 25:
					{
						const XPlane::AptStartup *before = std::get_if<XPlane::AptStartup>(&s.trafficRow);
						Check(airport->airport.startups[s.trafficRamp].airlines == "q", "traffic: the ramp start's airlines are typed over once more");
						ImGui::GetIO().AddKeyEvent(ImGuiKey_Backspace, true);
						ImGui::GetIO().AddKeyEvent(ImGuiKey_Backspace, false);
						if (before)
							ImGui::GetIO().AddInputCharactersUTF8(before->airlines.c_str());
						s.trafficPhase = 22;
						s.wait = 5;
						break;
					}

					case 22:
					{
						ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
						ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
						s.trafficPhase = 23;
						s.wait = 5;
						break;
					}

					case 23:
					{
						const XPlane::AptStartup *typed = std::get_if<XPlane::AptStartup>(&s.trafficRow);
						const bool same = typed && airport->airport.startups[s.trafficRamp] == *typed;
						const bool redone = EditorHistory::Redo() && airport->airport.startups[s.trafficRamp].airlines == "zz";
						Check(same && redone, "traffic: ... and typing them back is no edit: the undone one can still be redone");
						if (!redone)		// Then it is changed as if it had been
						{
							EditChanges::ChangeSet changes = EditChanges::Begin();
							const AirportEdit::Snapshot was = AirportEdit::Capture(airport->airport, AirportElementKind::Startup, s.trafficRamp);
							airport->airport.startups[s.trafficRamp].airlines = "zz";
							changes.rows.push_back({ AirportElementKind::Startup, s.trafficRamp, was, AirportEdit::Capture(airport->airport, AirportElementKind::Startup, s.trafficRamp), true });
							EditChanges::Record("Edit ramp start", std::move(changes));
						}
						// Then the ramp start is deleted in PROPERTIES
						s.trafficRampStarts = airport->airport.startups.size();
						if (ImGuiWindow *panel = ImGui::FindWindowByName("PROPERTIES###Properties"))
							ImGui::ActivateItemByID(panel->GetID(EditorUI::IconLabel(SEDX_ICON_TRASH, "Delete").c_str()));
						s.trafficPhase = 24;
						s.wait = 20;
						break;
					}

					case 24:
					{
						const std::vector<XPlane::AptStartup> &startups = airport->airport.startups;
						Check(startups.size() + 1 == s.trafficRampStarts, "traffic: Delete in PROPERTIES removes the ramp start");
						const XPlane::AptStartup *before = std::get_if<XPlane::AptStartup>(&s.trafficRow);
						XPlane::AptStartup edited = before ? *before : XPlane::AptStartup();
						edited.airlines = "zz";
						const bool back = EditorHistory::Undo() && startups.size() == s.trafficRampStarts && startups[s.trafficRamp] == edited;
						Check(back, "traffic: ... undo brings it back where it was");
						const bool restored = back && EditorHistory::Undo() && before && startups[s.trafficRamp] == *before;
						Check(restored, "traffic: ... and the undo before that changes that one, not the one after it");
						s.trafficPhase = restored ? 27 : 9;
						s.wait = 20;
						break;
					}

					case 27:
					{
						// A heading with more digits than PROPERTIES shows
						EditorSelection::Select(context, EditorSelection::Target::ForElement(AirportElementKind::Startup, s.trafficRamp));
						TransformTool::TransformSelection(0.0, 0.0, 0.1234, 1.0);
						s.trafficHeading = airport->airport.startups[s.trafficRamp].heading;
						s.trafficPhase = 28;
						s.wait = 20;
						break;
					}

					case 28:
					{
						// ... whose field is clicked and left again
						const ImGuiWindow *panel = ImGui::FindWindowByName("PROPERTIES###Properties");
						const ImGuiID grid = panel ? const_cast<ImGuiWindow *>(panel)->GetID("##AirportElement") : 0;
						ImGui::ActivateItemByID(ImGui::GetIDWithSeed("##Value", nullptr, ImGui::GetIDWithSeed("Heading", nullptr, grid)));
						s.trafficPhase = 29;
						s.wait = 5;
						break;
					}

					case 29:
					{
						ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
						ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
						s.trafficPhase = 30;
						s.wait = 10;
						break;
					}

					case 30:
					{
						const XPlane::AptStartup *before = std::get_if<XPlane::AptStartup>(&s.trafficRow);
						XPlane::AptStartup &startup = airport->airport.startups[s.trafficRamp];
						const bool kept = startup.heading == s.trafficHeading;
						EditorHistory::Undo();
						Check(before && s.trafficHeading != before->heading && kept && startup == *before, "traffic: a heading that is clicked in PROPERTIES and left again keeps all its digits, and is no edit");
						if (before)
							startup = *before;
						// Then the section is closed on a field that is being typed in
						const ImGuiWindow *panel = ImGui::FindWindowByName("PROPERTIES###Properties");
						const ImGuiID grid = panel ? const_cast<ImGuiWindow *>(panel)->GetID("##AirportElement") : 0;
						ImGui::ActivateItemByID(ImGui::GetIDWithSeed("##Value", nullptr, ImGui::GetIDWithSeed("Airlines", nullptr, grid)));
						s.trafficPhase = 31;
						s.wait = 5;
						break;
					}

					case 31:
					{
						ImGui::GetIO().AddInputCharactersUTF8("x");
						s.trafficPhase = 32;
						s.wait = 5;
						break;
					}

					case 32:
					{
						if (ImGuiWindow *panel = ImGui::FindWindowByName("PROPERTIES###Properties"))
							panel->StateStorage.SetInt(panel->GetID("AIRPORT"), 0);
						s.trafficAirport = EditorTraffic::GetAirportRevision();
						s.trafficPhase = 33;
						s.wait = 20;
						break;
					}

					case 33:
					{
						const XPlane::AptStartup *before = std::get_if<XPlane::AptStartup>(&s.trafficRow);
						XPlane::AptStartup &startup = airport->airport.startups[s.trafficRamp];
						const bool typed = startup.airlines == "x" && EditorTraffic::GetAirportRevision() != s.trafficAirport;
						const bool labeled = EditorHistory::GetUndoLabel() == "Edit ramp start";
						if (labeled)
							EditorHistory::Undo();
						Check(before && typed && labeled && startup == *before, "traffic: closing the section while typing in it is one edit too, and the checks see it");
						if (before)
							startup = *before;
						if (ImGuiWindow *panel = ImGui::FindWindowByName("PROPERTIES###Properties"))
							panel->StateStorage.SetInt(panel->GetID("AIRPORT"), 1);
						s.trafficPhase = 15;
						s.wait = 20;
						break;
					}

					case 15:
					{
						Check(EditorTraffic::GetProblems().size() == s.trafficProblems, "traffic: ... and the checks find what they did before");
						// Less traffic for an airline starts the run over
						s.trafficAirlines = EditorTraffic::GetAirlineTraffic();
						EditorTraffic::SetAirlineTraffic({ s.trafficAirline, 0, {} });
						s.trafficPhase = 16;
						s.wait = 5;
						break;
					}

					case 16:
					{
						const std::vector<XPlane::TrafficAirline> airlines = playback.GetRun().GetAirlines();
						const auto none = std::ranges::find(airlines, s.trafficAirline, &XPlane::TrafficAirline::code);
						Check(none != airlines.end() && none->share == 0.0 && playback.GetSeconds() == 0.0 &&
							std::ranges::none_of(playback.GetRun().GetAircraft(), [&](const XPlane::TrafficAircraft &aircraft) { return aircraft.airline == s.trafficAirline; }),
							std::format("traffic: without a share of the traffic {} has no aircraft in a new run", s.trafficAirline));
						// Its aircraft are numbered from 1 again: other ones than those that had the models
						size_t right = 0, wrongModel = 0, known = 0;		// Known: the library has an object for them
						for (const TrafficPlayer::Shown &aircraft : TrafficPlayer::GetAircraft())
						{
							const std::string model = TrafficModels::GetModel(aircraft.id);
							const std::vector<std::string> objects = XPlane::GetAircraftObjects(aircraft.type, aircraft.operation, aircraft.airline);
							const auto first = std::ranges::find_if(objects, [](const std::string &object) { return !XPlane::LibraryManager::Resolve(object).empty(); });
							known += first != objects.end() ? 1 : 0;
							if (!model.empty())
								++(first != objects.end() && *first == model ? right : wrongModel);
						}
						Check((right > 0 || known == 0) && wrongModel == 0, std::format("traffic: {} aircraft of the new run show as what they are, {} as another one", right, wrongModel));
						EditorTraffic::SetAirlineTraffic({ s.trafficAirline, 100, {} });
						for (const XPlane::AirlineTraffic &traffic : s.trafficAirlines)
							EditorTraffic::SetAirlineTraffic(traffic);
						s.trafficPhase = 9;
						break;
					}

					default:
					{
						TrafficPlayer::Pause();
						TrafficPlayer::Reset();
						Check(!TrafficPlayer::HasRun() && TrafficPlayer::GetAircraft().empty() && !TrafficModels::IsDrawn(s.trafficAircraft), "traffic: a reset takes the aircraft out of the scene");
						TrafficPlayer::GetScenario() = s.trafficScenario;
						TrafficPlayer::GetOptions() = s.trafficOptions;
						TrafficPlayer::SetSpeed(s.trafficSpeed);
						EditorTraffic::GetOverlays() = s.trafficOverlays;
						EditorTraffic::SelectAirline(s.trafficPicked);
						EditorSelection::Clear(context);
						if (s.trafficRig)
							EditorCamera::SetRig(*s.trafficRig);
						s.trafficPhase = 0;
						s.wait = 10;
						s.step = Step::Finish;
						break;
					}
				}
				break;
			}

			case Step::Finish:
				if (s.picked)
					EditorSelection::Select(context, *s.picked);
				EDITOR_INFO_TAG(LOG_TAG, "Done: {} passed, {} failed. Selected '{}' for the outline", s.passed, s.failed, s.picked ? EditorSelection::Describe(*s.picked) : std::string("nothing"));
				s.step = s.showcase ? Step::Showcase : (s.gizmoShowcase ? Step::GizmoShowcase : Step::Cleanup);
				break;

			case Step::GizmoShowcase:
			{
				// Each gizmo held for a few seconds for screenshots: its target selected and framed, then hovered or
				// halfway through a drag. Stages: move, rotate (object), scale (polygon), move, rotate (picked nodes)
				const int stage = s.showcaseStage;
				if (stage >= 5)
				{
					UI::SetScriptedMouse(std::nullopt);
					NodeTool::ClearNodeSelection();
					EditorTools::SetTool(EditorTools::Tool::Select);
					if (s.gizmoRig)
						EditorCamera::SetRig(*s.gizmoRig);
					EDITOR_INFO_TAG(LOG_TAG, "Gizmo showcase finished");
					s.step = Step::Cleanup;
					break;
				}
				bool ready = false;
				if (stage <= 1 && FindItem(s.gizmoObject))
				{
					EditorSelection::Select(context, Target::ForItem(s.gizmoObject));
					EditorTools::SetTool(stage == 0 ? EditorTools::Tool::Move : EditorTools::Tool::Rotate);
					ready = true;
				}
				else if (stage == 2 && FindItem(s.gizmoShape))
				{
					EditorSelection::Select(context, Target::ForItem(s.gizmoShape));
					EditorTools::SetTool(EditorTools::Tool::Scale);
					ready = true;
				}
				else if (stage >= 3 && s.gizmoPavement != ~0u)
				{
					EditorTools::SetTool(EditorTools::Tool::Nodes);
					EditorSelection::Select(context, Target::ForElement(AirportElementKind::Pavement, s.gizmoPavement));
					ready = true;
				}
				if (!ready)
				{
					++s.showcaseStage;
					break;
				}
				if (stage != 1 && stage != 4)
					EditorTools::FrameSelection();
				s.dragPhase = -1;
				s.wait = 60;
				s.step = Step::GizmoShowcaseHold;
				break;
			}

			case Step::GizmoShowcaseHold:
			{
				static constexpr const char *STAGES[] = { "move", "rotate", "scale", "nodes move", "nodes rotate" };
				const int stage = s.showcaseStage;
				if (s.dragPhase == -1)
				{
					// Nodes: three picked with the node tool, then W or E
					if (stage >= 3)
					{
						NodeTool::SelectNode(0, 0, 0, false);
						NodeTool::SelectNode(0, 0, 1, true);
						NodeTool::SelectNode(0, 0, 2, true);
						EditorTools::SetTool(stage == 3 ? EditorTools::Tool::Move : EditorTools::Tool::Rotate);
						s.wait = 3;
					}
					s.dragPhase = -2;
					break;
				}
				if (s.dragPhase == -3)
				{
					// Hovered: hold, then hand the mouse back
					if (--s.holdFrames > 0)
						break;
					UI::SetScriptedMouse(std::nullopt);
					++s.showcaseStage;
					s.step = Step::GizmoShowcase;
					break;
				}

				const bool hover = stage == 0 || stage == 3;
				const ViewportGizmo::Handle handle = stage == 0 ? ViewportGizmo::AxisX : (stage == 3 ? ViewportGizmo::PlaneXZ : (stage == 2 ? ViewportGizmo::AxisX : ViewportGizmo::AxisY));
				ImVec2 grip, center;
				ViewportGizmo::Frame frame;
				if (!ViewportGizmo::GetHandleScreen(handle, grip) || !ViewportGizmo::GetFrame(frame) || !view.WorldToScreen(frame.pivot, center))
				{
					EDITOR_WARN_TAG(LOG_TAG, "Gizmo showcase: {} has no handle to show", STAGES[stage]);
					++s.showcaseStage;
					s.step = Step::GizmoShowcase;
					break;
				}
				s.holdFrames = 300;
				EDITOR_INFO_TAG(LOG_TAG, "Gizmo showcase: {} for {} frames (from frame {})", STAGES[stage], s.holdFrames, s.frames);
				if (hover)
				{
					UI::SetScriptedMouse(grip, false);
					s.dragPhase = -3;
					break;
				}
				// Halfway through a drag: turned 40 degrees on screen, or scaled x1.4
				const ImVec2 held = stage == 2 ? ScreenAdd(center, ScreenAdd(grip, center, -1.0f), 1.4f) : ScreenTurn(grip, center, 40.0 / 57.29577951308232);
				++s.showcaseStage;
				StartDrag(s, handle, grip, held, held, Step::GizmoShowcase);
				s.dragHold = true;
				break;
			}

			case Step::Showcase:
			{
				// The pavement tested above as a B-spline, beside a painted line (or another pavement) edited with handles
				XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				if (!airport || s.pavement == ~0u)
				{
					EDITOR_INFO_TAG(LOG_TAG, "Showcase: no airport pavement to show");
					s.step = Step::Done;
					break;
				}
				// The painted line or pavement nearest the tested pavement, so both fill the view
				const XPlane::AptAirport &apt = airport->airport;
				const auto center = [](const XPlane::AptNodeChain &chain)
				{
					double latitude = 0.0, longitude = 0.0;
					for (const XPlane::AptNode &node : chain.nodes)
					{
						latitude += node.latitude;
						longitude += node.longitude;
					}
					const double count = static_cast<double>(std::max<size_t>(1, chain.nodes.size()));
					return std::pair{ latitude / count, longitude / count };
				};
				const auto [baseLatitude, baseLongitude] = center(apt.pavements[s.pavement].rings[0]);
				double nearest = 1e30;
				const auto consider = [&](const AirportElementKind kind, const uint32_t index, const std::vector<XPlane::AptNodeChain> &chains)
				{
					if (chains.empty() || chains[0].nodes.size() < 3)
						return;
					const auto [latitude, longitude] = center(chains[0]);
					const double distance = std::hypot(latitude - baseLatitude, (longitude - baseLongitude) * std::cos(baseLatitude * 0.017453292519943295));
					if (distance < nearest)
					{
						nearest = distance;
						s.showcaseOther = Target::ForElement(kind, index);
					}
				};
				for (uint32_t i = 0; i < apt.linearFeatures.size(); ++i)
					consider(AirportElementKind::LinearFeature, i, apt.linearFeatures[i].chains);
				for (uint32_t i = 0; i < apt.pavements.size(); ++i)
					if (i != s.pavement)
						consider(AirportElementKind::Pavement, i, apt.pavements[i].rings);
				if (s.roadItems.size() == 5 && FindItem(s.roadItems[3]))
					s.showcaseOther = Target::ForItem(s.roadItems[3]);	// The road the road tests made, drawn from roads.net

				const Target pavement = Target::ForElement(AirportElementKind::Pavement, s.pavement);
				s.showcaseRows.clear();
				for (const std::optional<Target> &target : { std::optional<Target>(pavement), s.showcaseOther })
					if (target && target->type == EditorSelection::TargetType::AirportElement)
						s.showcaseRows.emplace_back(*target, AirportEdit::Capture(apt, target->kind, target->index));
				EditorTools::SetTool(EditorTools::Tool::Nodes);
				EditorSelection::Select(context, pavement);
				s.wait = 2;
				s.step = Step::ShowcaseSpline;
				break;
			}

			case Step::ShowcaseSpline:
			{
				NodeTool::SelectAllNodes();
				const uint64_t revision = EditorHistory::GetRevision();
				NodeTool::SetBSpline(true);
				s.showcaseEdits += EditorHistory::GetRevision() != revision ? 1 : 0;
				NodeTool::ClearNodeSelection();
				std::vector<Target> targets = { Target::ForElement(AirportElementKind::Pavement, s.pavement) };
				if (s.showcaseOther)
					targets.push_back(*s.showcaseOther);
				EditorSelection::Select(context, targets);
				s.wait = 3;
				s.step = Step::ShowcaseNodes;
				break;
			}

			case Step::ShowcaseNodes:
			{
				// A smooth node selected on the second shape: its handles and the node shapes show
				if (s.showcaseOther && NodeTool::SelectNode(1, 0, 1, false))
				{
					const uint64_t revision = EditorHistory::GetRevision();
					NodeTool::SetSelectedNodeType(Splines::NodeType::Smooth);
					s.showcaseEdits += EditorHistory::GetRevision() != revision ? 1 : 0;
				}
				EditorTools::FrameSelection();
				s.holdFrames = 2400;
				EDITOR_INFO_TAG(LOG_TAG, "Showcase: '{}' as a B-spline beside '{}' with a smooth node selected, for {} frames (from frame {})",
					EditorSelection::Describe(Target::ForElement(AirportElementKind::Pavement, s.pavement)), s.showcaseOther ? EditorSelection::Describe(*s.showcaseOther) : std::string("nothing"),
					s.holdFrames, s.frames);
				s.step = Step::ShowcaseHold;
				break;
			}

			case Step::ShowcaseHold:
				if (--s.holdFrames <= 0)
					s.step = Step::ShowcaseUndo;
				break;

			case Step::ShowcaseUndo:
			{
				for (int i = 0; i < s.showcaseEdits; ++i)
					EditorHistory::Undo();
				XPlane::AirportDocument *airport = EditorAirports::GetDocument();
				bool restored = airport != nullptr;
				for (const auto &[target, row] : s.showcaseRows)
				{
					const std::vector<XPlane::AptNodeChain> *now = airport ? AirportEdit::GetChains(airport->airport, target.kind, target.index) : nullptr;
					const std::vector<XPlane::AptNodeChain> *before = ShapeChains(row);
					restored &= now && before && SameChains(*now, *before);
				}
				Check(restored, "the showcase's edits are undone (" + std::to_string(s.showcaseEdits) + " steps)");
				NodeTool::ClearNodeSelection();
				EditorTools::SetTool(EditorTools::Tool::Select);
				if (s.picked)
					EditorSelection::Select(context, *s.picked);
				EDITOR_INFO_TAG(LOG_TAG, "Showcase finished");
				s.step = Step::Cleanup;
				break;
			}

			case Step::Cleanup:
			{
				// The road tests' items go (the project is reopened from its file just after anyway, when it can be)
				for (auto it = s.roadItems.rbegin(); it != s.roadItems.rend(); ++it)
					if (FindItem(*it))
						EditorProjects::RemoveItem(*it, context);
				s.roadItems.clear();
				// Every edit above was undone, but the project still counts as edited: open it again from its file so
				// the run leaves no recovery data behind (unless unsaved work from an earlier session is waiting)
				s.step = Step::Done;
				if (!EditorProjects::IsDirty())
					break;
				if (s.failed > 0 || s.hadRecovery)
				{
					EDITOR_WARN_TAG(LOG_TAG, "The project stays marked as edited ({})", s.failed > 0 ? "checks failed: kept for a look" : "it had unsaved work from an earlier session");
					break;
				}
				if (EditorProjects::Revert(context))
				{
					EDITOR_INFO_TAG(LOG_TAG, "Reopened the project from its file: the test leaves no unsaved changes");
					s.wait = 30;
					s.step = Step::Reselect;
				}
				break;
			}

			case Step::Reselect:
				if (s.picked)
					EditorSelection::Select(context, *s.picked);
				s.step = Step::Done;
				break;

			case Step::Done:
				break;
		}
	}
}

// -------------------------------------------------------
