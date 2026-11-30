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
 * lighting_editor_selftest.cpp
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#include "lighting_editor_selftest.h"
#include "edit_changes.h"
#include "editor_history.h"
#include "editor_project.h"
#include "editor_visibility.h"
#include "lighting_editor.h"
#include "lighting_stage.h"
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>
#include <SceneryEditorX/core/application/application.h>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/renderer/renderer.h>
#include <SceneryEditorX/scene/entity.h>
#include <SceneryEditorX/scene/scene.h>
#include <SceneryEditorX/xplane/xp_datarefs.h>
#include <SceneryEditorX/xplane/xp_object.h>
#include <SceneryEditorX/xplane/xp_scene.h>
#include <SceneryEditorX/xplane/xp_text.h>

// -------------------------------------------------------

namespace SceneryEditorX::LightingSelfTest
{
	namespace fs = std::filesystem;

	namespace
	{
		constexpr const char *LOG_TAG = "SelfTest";
		constexpr uint32_t SETTLE_FRAMES = 120;		// Before starting: the scene loads
		constexpr uint32_t PROJECT_SETTLE_FRAMES = 600;	// With --project: after it opened, while its scenery builds
		constexpr uint32_t WAIT_FRAMES = 900;		// For a load to show
		constexpr uint32_t STATE_FRAMES = 6;		// For a light state to reach the sprites
		constexpr uint32_t APPLY_FRAMES = 3;		// EditorVisibility applies hides in its Tick, the frame after a change

		enum class Step : uint8_t
		{
			Settle,
			Enter,
			WaitShown,
			Add,
			WaitAdded,
			Move,
			LeaveInFlight,
			CheckLeftInFlight,
			Reenter,
			WaitReshown,
			Variant,
			StateOff,
			CheckOff,
			StateOn,
			CheckOn,
			Broken,
			WaitBroken,
			Leave,
			CheckLeft,
			SwapItem,
			SwapCheck,
			Finish,
			Done
		};

		struct Before
		{
			size_t hidden = 0;
			bool dirty = false;
			XPlane::DatarefEnvironment environment;
			bool grid = true;
		};

		struct State
		{
			bool enabled = false;
			bool waitForProject = false;	// --project on the command line
			Step step = Step::Settle;
			uint32_t frames = 0;
			uint32_t passed = 0;
			uint32_t failed = 0;
			fs::path folder;			// The temporary pack
			fs::path object;			// Its OBJ
			std::string text;			// As written
			std::string named;			// lights.txt names used (empty without lights.txt)
			bool haveCatalog = false;
			Before before;
			int added = -1;
			float addedWorld[3] = { 0.0f, 0.0f, 0.0f };
			float addedPosition[3] = { 0.0f, 0.0f, 0.0f };
			// A project object item given another item's file (what a light variant for a placement does)
			std::string swapItem;
			std::string swapFrom;		// Its resource
			std::string swapTo;			// The other item's
			fs::path swapFromFile;
			fs::path swapToFile;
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
				EDITOR_INFO_TAG(LOG_TAG, "PASS lighting: {}", what);
			}
			else
			{
				++s.failed;
				EDITOR_ERROR_TAG(LOG_TAG, "FAIL lighting: {}", what);
			}
		}

		size_t HiddenCount()
		{
			size_t hidden = 0;
			for (const Entity *entity : Scene::GetEntities())
				hidden += entity && *entity && entity->IsHidden() ? 1 : 0;
			return hidden;
		}

		Before Capture()
		{
			Before before;
			before.hidden = HiddenCount();
			before.dirty = EditorProjects::IsDirty();
			before.environment = XPlane::Datarefs::GetEnvironment();
			before.grid = Renderer::IsGridVisible();
			return before;
		}

		void CheckRestored(const Before &before, const std::string &when)
		{
			const XPlane::DatarefEnvironment &environment = XPlane::Datarefs::GetEnvironment();
			Check(!LightingEditor::IsActive(), when + ": the workspace is closed");
			Check(!EditorVisibility::IsStaged() && LightingStage::GetRoot() == 0, when + ": the stage is gone");
			Check(HiddenCount() == before.hidden, when + ": the scene's hidden entities are as before (" + std::to_string(HiddenCount()) + ")");
			Check(EditorProjects::IsDirty() == before.dirty, when + ": the project's modified flag is as before");
			Check(environment.forceLightsOn == before.environment.forceLightsOn && environment.forceLightsOff == before.environment.forceLightsOff &&
					  environment.steadyLights == before.environment.steadyLights,
				when + ": the lights environment is put back");
			Check(Renderer::IsGridVisible() == before.grid, when + ": the grid is as before");
		}

		/* @brief An omnidirectional named light and a parameterized one from lights.txt (what the test OBJ uses). */
		void ChooseLights(State &s, std::string &param, std::string &paramArgs)
		{
			const std::shared_ptr<const XPlane::LightCatalog> catalog = XPlane::ObjectAsset::GetLightCatalog();
			s.haveCatalog = catalog != nullptr;
			s.named = "missing_light";
			param = "missing_param_light";
			paramArgs = "1 1 1";
			if (!catalog)
				return;
			bool namedFound = false, paramFound = false;
			for (const XPlane::LightDefinition *definition : catalog->GetDefinitions())
			{
				XPlane::EditableLight light;
				light.name = definition->name;
				light.kind = definition->params.empty() ? XPlane::Obj8Light::Kind::Named : XPlane::Obj8Light::Kind::Param;
				if (!definition->params.empty())
					light.args = XPlane::DefaultLightArgs(*definition);
				XPlane::ResolvedLight resolved;
				catalog->Resolve(XPlane::ToObj8Light(light), resolved);
				if (!namedFound && definition->params.empty() && !resolved.billboards.empty())
				{
					const XPlane::LightBillboardSpec &billboard = resolved.billboards.front();
					const bool omni = std::abs(billboard.direction[0]) + std::abs(billboard.direction[1]) + std::abs(billboard.direction[2]) < 1e-4f;
					if (omni && !billboard.customTexture && billboard.processor == XPlane::LightProcessor::None && billboard.frequency == 0.0f && !billboard.day)
					{
						s.named = definition->name;
						namedFound = true;
					}
				}
				if (!paramFound && !definition->params.empty())
				{
					param = definition->name;
					paramArgs.clear();
					for (const std::string &arg : light.args)
						paramArgs += (paramArgs.empty() ? "" : " ") + arg;
					paramFound = true;
				}
			}
		}

		bool WriteObject(State &s)
		{
			std::string param, paramArgs;
			ChooseLights(s, param, paramArgs);
			s.folder = fs::temp_directory_path() / "sedx_lighting_selftest";
			std::error_code ec;
			fs::remove_all(s.folder, ec);
			fs::create_directories(s.folder / "pack" / "objects", ec);
			s.object = s.folder / "pack" / "objects" / "lighting_test.obj";
			// CRLF, two LODs, the named light in both, a parameterized light in an animation group
			s.text = "I\r\n800\r\nOBJ\r\n\r\nPOINT_COUNTS 0 0 0 0\r\n"
					 "ATTR_LOD 0 1000\r\n"
					 "LIGHT_NAMED\t" + s.named + "\t0 1 0\r\n"
					 "ANIM_begin\r\n"
					 "\tLIGHT_PARAM " + param + " 2 1 0 " + paramArgs + "\r\n"
					 "ANIM_end\r\n"
					 "ATTR_LOD 1000 5000\r\n"
					 "LIGHT_NAMED\t" + s.named + "\t0 1 0\r\n"
					 "# end\r\n";
			std::string error;
			return VFS::WriteFileAtomic(s.object, s.text, &error);
		}

		XPlane::XPlaneObjectComponent *Stage()
		{
			XPlane::XPlaneObjectComponent *object = LightingStage::GetObjectComponent();
			return object && object->loaded && object->asset && object->asset->IsReady() ? object : nullptr;
		}

		/* @brief The text's lines that aren't light commands (what a variant must keep as it was). */
		std::vector<std::string> OtherLines(const std::string &text)
		{
			std::vector<std::string> lines;
			XPlane::LineReader reader(text);
			std::string_view line;
			while (reader.Next(line))
			{
				if (!XPlane::Trim(line).starts_with("LIGHT"))
					lines.emplace_back(line);
			}
			return lines;
		}

		void Advance(State &s, const Step next)
		{
			s.step = next;
			s.frames = 0;
		}
	}

	void Enable()
	{
		State &s = S();
		s.enabled = true;
		if (const PlatformContext *platform = Application::Get().GetPlatformContext())
		{
			for (const std::string &arg : platform->GetCommandLineArgs())
				s.waitForProject |= arg == "--project";
		}
	}

	bool IsEnabled()
	{
		return S().enabled;
	}

	void Tick(EditorContext *context)
	{
		State &s = S();
		if (!s.enabled || s.step == Step::Done)
			return;
		++s.frames;

		switch (s.step)
		{
			case Step::Settle:
			{
				// With --project, its scenery first (the point is that the open project comes through untouched)
				if (s.waitForProject && !EditorProjects::GetDocument())
				{
					s.frames = 0;
					break;
				}
				if (s.frames < (s.waitForProject ? PROJECT_SETTLE_FRAMES : SETTLE_FRAMES) || !Scene::GetActive())
					break;
				if (s.waitForProject)
					Check(EditorProjects::GetDocument() != nullptr, "the project is open before entering");
				{
					const bool written = WriteObject(s);	// Before the message reads its path
					Check(written, "the test object is written to " + s.object.string());
				}
				s.before = Capture();
				Advance(s, Step::Enter);
				break;
			}

			case Step::Enter:
			{
				LightingEditor::Enter(context);
				Check(LightingEditor::IsActive(), "entering opens the workspace");
				Check(EditorVisibility::IsStaged() && EditorVisibility::GetStageRoot() == LightingStage::GetRoot(), "entering stages the scene");
				std::string error;
				Check(LightingEditor::OpenFile(s.object, 0, &error), "the object opens (" + error + ")");
				const XPlane::LightDocument *document = LightingEditor::GetDocument();
				Check(document && document->lights.size() == 2, "the named light's two LOD copies are one light, the grouped one another");
				Check(document && document->lights.size() == 2 && document->lights[0].lines.size() == 2 && document->lights[1].node >= 0,
					"the copies and the animation group are read");
				Advance(s, Step::WaitShown);
				break;
			}

			case Step::WaitShown:
				if (!Stage() && s.frames < WAIT_FRAMES)
					break;
				Check(Stage() != nullptr, "the object shows on the stage");
				if (Stage())
				{
					const uint64_t object = LightingEditor::GetStageObject();
					Check(EditorProjects::FindItemForEntity(object).empty(), "the stage's object isn't a project item");
					const Entity entity = Scene::TryGetEntityWithUUID(UUID(object));
					const Entity parent = entity ? entity.GetParent() : Entity();
					Check(parent && static_cast<uint64_t>(parent.GetUUID()) == LightingStage::GetRoot(), "the object sits under the stage root");
					Check(Stage()->lodOverride == -2, "the stage draws every LOD");
					if (s.waitForProject)
						Check(HiddenCount() > s.before.hidden, "the project's scenery is hidden behind the stage (" + std::to_string(HiddenCount()) + " entities)");
				}
				Advance(s, Step::Add);
				break;

			case Step::Add:
			{
				const float at[3] = { 1.0f, 1.0f, 1.0f };
				s.added = LightingEditor::AddLight(s.named, at);
				if (s.added < 0 && !s.haveCatalog)
					s.added = LightingEditor::AddCustomLight(XPlane::Obj8Light::Kind::SpillCustom, at);
				const XPlane::LightDocument *document = LightingEditor::GetDocument();
				Check(s.added >= 0 && document && document->lights.size() == 3, "adding a light adds one");
				Check(s.added >= 0 && document && document->lights[static_cast<size_t>(s.added)].lines.size() == 2, "the new light is written into both LODs");
				Check(LightingEditor::HasUnsavedChanges() && LightingEditor::CanUndo(), "the edit is unsaved and undoable");
				Advance(s, Step::WaitAdded);
				break;
			}

			case Step::WaitAdded:
			{
				const XPlane::XPlaneObjectComponent *stage = Stage();
				const bool reloaded = stage && stage->asset->IsPrivate() && stage->asset->GetData().lights.size() == 5;
				if (!reloaded && s.frames < WAIT_FRAMES)
					break;
				Check(reloaded, "the stage reloads a private copy holding the new light's copies");
				Advance(s, Step::Move);
				break;
			}

			case Step::Move:
			{
				const int light = s.added;
				const XPlane::LightDocument *document = LightingEditor::GetDocument();
				if (!document || light < 0)
				{
					Check(false, "a light to move");
					Advance(s, Step::LeaveInFlight);
					break;
				}
				std::copy_n(document->lights[static_cast<size_t>(light)].position, 3, s.addedPosition);
				Check(LightingEditor::GetLightWorld(light, s.addedWorld), "the new light has a world position");
				LightingEditor::Edit("Move light", [light](XPlane::LightDocument &edited)
				{
					edited.lights[static_cast<size_t>(light)].position[0] += 1.0f;
					return true;
				});
				float moved[3];
				Check(LightingEditor::GetLightWorld(light, moved) && std::abs(moved[0] - (s.addedWorld[0] + 1.0f)) < 1e-4f &&
						  std::abs(moved[1] - s.addedWorld[1]) < 1e-4f && std::abs(moved[2] - s.addedWorld[2]) < 1e-4f,
					"a move moves the light by a meter");
				Check(LightingEditor::Undo(), "the move undoes");
				const float *undone = LightingEditor::GetDocument()->lights[static_cast<size_t>(light)].position;
				Check(undone[0] == s.addedPosition[0] && undone[1] == s.addedPosition[1] && undone[2] == s.addedPosition[2], "undo puts the position back bit for bit");
				Check(LightingEditor::Redo() && LightingEditor::GetDocument()->lights[static_cast<size_t>(light)].position[0] == s.addedPosition[0] + 1.0f,
					"redo moves it again");
				Advance(s, Step::LeaveInFlight);
				break;
			}

			case Step::LeaveInFlight:
			{
				// An edit, then leaving in the same frame: its reload is still to come
				const int light = s.added;
				LightingEditor::Edit("Move light", [light](XPlane::LightDocument &edited)
				{
					if (light >= 0 && static_cast<size_t>(light) < edited.lights.size())
						edited.lights[static_cast<size_t>(light)].position[2] += 1.0f;
					return true;
				});
				using LightingEditor::PendingAction;
				// Opening another object asks first and keeps the edits until they're dropped
				const fs::path other = s.folder / "pack" / "objects" / "other.obj";
				VFS::WriteFileAtomic(other, "I\r\n800\r\nOBJ\r\n\r\nPOINT_COUNTS 0 0 0 0\r\n");
				Check(!LightingEditor::OpenFile(other) && LightingEditor::GetPendingAction() == PendingAction::Open, "opening another object with unsaved edits asks first");
				Check(LightingEditor::GetFile() == s.object && LightingEditor::HasUnsavedChanges(), "the edits stay while it asks");
				LightingEditor::CancelPending();
				Check(LightingEditor::GetPendingAction() == PendingAction::None && LightingEditor::GetFile() == s.object, "cancelling keeps the object open");
				// Quitting asks first; quitting happens only once the edits are saved or dropped
				bool quit = false;
				Check(!LightingEditor::ConfirmQuit([&quit] { quit = true; }) && LightingEditor::GetPendingAction() == PendingAction::Quit && !quit,
					"quitting with unsaved edits asks first");
				LightingEditor::CancelPending();
				Check(!quit && LightingEditor::GetPendingAction() == PendingAction::None, "cancelling the quit keeps the editor running");
				Check(!LightingEditor::ConfirmQuit([&quit] { quit = true; }), "quitting asks again");
				LightingEditor::ContinuePending(context);
				Check(quit && LightingEditor::IsActive(), "discarding the edits lets the quit go on");
				Check(!LightingEditor::Leave(context, false) && LightingEditor::GetPendingAction() == PendingAction::Leave, "leaving with unsaved edits asks first");
				LightingEditor::CancelPending();
				Check(LightingEditor::Leave(context, true), "leaving without saving goes");
				Advance(s, Step::CheckLeftInFlight);
				break;
			}

			case Step::CheckLeftInFlight:
				if (s.frames < APPLY_FRAMES)
					break;
				CheckRestored(s.before, "after leaving with a reload in flight");
				Advance(s, Step::Reenter);
				break;

			case Step::Reenter:
				if (s.frames < 10)
					break;
				LightingEditor::Enter(context);
				Check(LightingEditor::GetFile() == s.object, "entering again reopens the last object");
				Check(LightingEditor::GetDocument() && LightingEditor::GetDocument()->lights.size() == 2 && !LightingEditor::HasUnsavedChanges(),
					"the discarded edits are gone");
				Advance(s, Step::WaitReshown);
				break;

			case Step::WaitReshown:
				if (!Stage() && s.frames < WAIT_FRAMES)
					break;
				Check(Stage() != nullptr, "the object shows again");
				Advance(s, Step::Variant);
				break;

			case Step::Variant:
			{
				const float at[3] = { 1.0f, 1.0f, 1.0f };
				int added = LightingEditor::AddLight(s.named, at);
				if (added < 0 && !s.haveCatalog)
					added = LightingEditor::AddCustomLight(XPlane::Obj8Light::Kind::SpillCustom, at);
				Check(added >= 0, "a light to save in the variant");
				const std::string command = added >= 0 ? XPlane::FormatLightCommand(LightingEditor::GetDocument()->lights[static_cast<size_t>(added)]) : std::string();
				std::string error;
				const fs::path out = s.folder / "out";
				Check(!LightingEditor::CanSaveInPlace(), "another pack's object isn't saved in place");
				// Names that don't work on every platform are refused before anything is written (Windows' reserved
				// device names are covered by the VFS tests: a build without the check would write to the device)
				for (const char *name : { "..", "name.", "name " })
				{
					std::string refused;
					const bool ok = !LightingEditor::SaveVariant(name, false, &refused, out) && !refused.empty() && LightingEditor::GetFile() == s.object;
					Check(ok, std::string("the variant name '") + name + "' is refused (" + refused + ")");	// After the call: it fills refused
				}
				Check(LightingEditor::SaveVariant("lighting_test_lit", false, &error, out), "the variant saves (" + error + ")");
				const fs::path written = LightingEditor::GetFile();
				std::string text;
				Check(written.parent_path() == out && VFS::ReadFile(written, text), "the variant is written into the folder and editing goes on in it");
				Check(OtherLines(text) == OtherLines(s.text), "the variant keeps every line but the lights");
				Check(text.find("\r\n") != std::string::npos && text.find("\n\n") == std::string::npos, "the variant keeps CRLF line endings");
				size_t copies = 0;
				XPlane::LineReader reader(text);
				std::string_view line;
				while (reader.Next(line))
					copies += !command.empty() && XPlane::Trim(line) == command ? 1 : 0;
				Check(copies == 2, "the variant has the new light in both LODs");
				std::string original;
				Check(VFS::ReadFile(s.object, original) && original == s.text, "the original object is untouched");
				Advance(s, Step::StateOff);
				break;
			}

			case Step::StateOff:
				if (!Stage() && s.frames < WAIT_FRAMES)
					break;
				LightingEditor::SetLightState(LightingEditor::LightState::Off);
				Advance(s, Step::CheckOff);
				break;

			case Step::CheckOff:
				if (s.frames < STATE_FRAMES)
					break;
				Check(Stage() && Stage()->visibleBillboards == 0, "Off: no sprites show");
				Check(XPlane::Datarefs::GetNightFactor() == 0.0f, "Off: the night factor is 0");
				LightingEditor::SetLightState(LightingEditor::LightState::On);
				Advance(s, Step::CheckOn);
				break;

			case Step::StateOn:
			case Step::CheckOn:
				if (s.frames < STATE_FRAMES)
					break;
				if (s.haveCatalog)
					Check(Stage() && Stage()->visibleBillboards > 0, "On: the sprites show (" + std::to_string(Stage() ? Stage()->visibleBillboards : 0) + ")");
				else
					EDITOR_WARN_TAG(LOG_TAG, "SKIP lighting: no lights.txt, so no sprites to count");
				Check(XPlane::Datarefs::GetEnvironment().steadyLights && XPlane::Datarefs::GetNightFactor() == 1.0f, "On: lights forced on and steady");
				Advance(s, Step::Broken);
				break;

			case Step::Broken:
			{
				// An object that parses but has nothing to draw: its load fails, and that must leave everything as it was
				const fs::path broken = s.folder / "pack" / "objects" / "broken.obj";
				VFS::WriteFileAtomic(broken, "I\r\n800\r\nOBJ\r\n\r\nPOINT_COUNTS 0 0 0 0\r\n");
				// An unsaved edit in the variant, dropped to open another object
				const float at[3] = { 0.0f, 2.0f, 0.0f };
				LightingEditor::AddCustomLight(XPlane::Obj8Light::Kind::SpillCustom, at);
				Check(!LightingEditor::OpenFile(broken) && LightingEditor::GetPendingAction() == LightingEditor::PendingAction::Open,
					"another object waits while the variant has unsaved edits");
				LightingEditor::ContinuePending(context);
				Check(LightingEditor::GetFile() == broken && !LightingEditor::HasUnsavedChanges() && LightingEditor::GetDocument() != nullptr,
					"discarding the edits opens it: an object without lights or triangles opens (nothing to edit)");
				std::string error;
				const fs::path garbage = s.folder / "pack" / "objects" / "garbage.obj";
				VFS::WriteFileAtomic(garbage, "not an object");
				Check(!LightingEditor::OpenFile(garbage, 0, &error) && !error.empty(), "a file that isn't an OBJ is refused with a reason");
				LightingEditor::OpenFile(broken);
				Advance(s, Step::WaitBroken);
				break;
			}

			case Step::WaitBroken:
				if (LightingEditor::GetStatus().find("Could not load") == std::string::npos && s.frames < WAIT_FRAMES)
					break;
				Check(LightingEditor::GetStatus().find("Could not load") != std::string::npos, "a failed load says so");
				Check(LightingEditor::GetStageObject() == 0 && LightingEditor::IsActive(), "a failed load leaves the stage empty and the workspace open");
				Advance(s, Step::Leave);
				break;

			case Step::Leave:
				Check(LightingEditor::Leave(context, true), "leaving after saving a variant");
				Advance(s, Step::CheckLeft);
				break;

			case Step::CheckLeft:
				if (s.frames < APPLY_FRAMES)
					break;
				CheckRestored(s.before, "after leaving");
				Advance(s, Step::SwapItem);
				break;

			case Step::SwapItem:
			{
				// With a project that has nothing unsaved (the test drops its edit by reverting it afterwards): an object
				// item given another file, as a light variant for its placement does, is drawn with that file
				Advance(s, Step::Finish);
				if (!s.waitForProject || s.before.dirty || !EditorProjects::GetDocument())
				{
					if (s.waitForProject)
						EDITOR_WARN_TAG(LOG_TAG, "SKIP lighting: the project has unsaved changes, so no item is changed");
					break;
				}
				const ProjectFile::SceneryItem *first = nullptr;
				const ProjectFile::SceneryItem *second = nullptr;
				const ProjectFile::ProjectDocument &project = *EditorProjects::GetDocument();
				project.GetProject().ForEachItem([&](const ProjectFile::SceneryItem &item, int)
				{
					const XPlane::XPlaneObjectComponent *object = item.kind == ProjectFile::ItemKind::Object && !item.hidden
						? XPlane::SceneObjects::FindObject(EditorProjects::GetPlacedEntity(item.id)) : nullptr;
					if (!object || !object->asset)
						return true;
					if (!first)
						first = &item;
					else if (item.resource != first->resource)
						second = &item;
					return second == nullptr;
				});
				if (!second)
				{
					EDITOR_WARN_TAG(LOG_TAG, "SKIP lighting: the project doesn't place two different objects");
					break;
				}
				s.swapItem = first->id;
				s.swapFrom = first->resource;
				s.swapTo = second->resource;
				s.swapFromFile = EditorProjects::ResolveResourceFile(s.swapFrom);
				s.swapToFile = EditorProjects::ResolveResourceFile(s.swapTo);

				ProjectFile::SceneryItem *item = EditorProjects::GetDocument()->FindItem(s.swapItem);
				EditChanges::ChangeSet changes = EditChanges::Begin();
				const ProjectFile::SceneryItem before = *item;
				item->resource = s.swapTo;
				item->library.clear();
				changes.items.push_back({ before, *item });
				EditChanges::Publish(changes);
				EditChanges::Record("Use another object (lighting self-test)", std::move(changes));
				Advance(s, Step::SwapCheck);
				break;
			}

			case Step::SwapCheck:
			{
				if (s.frames < APPLY_FRAMES)
					break;
				const auto drawn = [&s]() -> const XPlane::XPlaneObjectComponent *
				{
					return XPlane::SceneObjects::FindObject(EditorProjects::GetPlacedEntity(s.swapItem));
				};
				const XPlane::XPlaneObjectComponent *object = drawn();
				Check(object && object->asset && XPlane::ObjectAsset::IsSameFile(object->asset->GetPath(), s.swapToFile) && object->virtualPath == s.swapTo,
					"a project object given another file draws it (" + s.swapTo + ")");
				Check(EditorHistory::Undo(), "the change undoes");
				object = drawn();
				Check(object && object->asset && XPlane::ObjectAsset::IsSameFile(object->asset->GetPath(), s.swapFromFile) && object->virtualPath == s.swapFrom,
					"undoing draws its own file again (" + s.swapFrom + ")");
				object = EditorHistory::Redo() ? drawn() : nullptr;
				Check(object && object->asset && XPlane::ObjectAsset::IsSameFile(object->asset->GetPath(), s.swapToFile), "redoing draws the other file again");
				// Back to the project as saved: no recovery data kept for the test's edit
				if (!EditorProjects::Revert(context))
					EditorProjects::Close(context, true);
				Check(!EditorProjects::IsDirty(), "the project is back as it was saved");
				Advance(s, Step::Finish);
				break;
			}

			case Step::Finish:
				{
					std::error_code ec;
					fs::remove_all(s.folder, ec);
				}
				EDITOR_INFO_TAG(LOG_TAG, "Lighting self-test: {} passed, {} failed", s.passed, s.failed);
				Advance(s, Step::Done);
				break;

			case Step::Done:
				break;
		}
	}
}

// -------------------------------------------------------
