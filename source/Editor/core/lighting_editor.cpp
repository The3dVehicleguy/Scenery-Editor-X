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
 * lighting_editor.cpp
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#include "lighting_editor.h"
#include "edit_changes.h"
#include "editor_camera.h"
#include "editor_commands.h"
#include "editor_context.h"
#include "editor_project.h"
#include "editor_visibility.h"
#include "lighting_stage.h"
#include <algorithm>
#include <chrono>
#include <portable-file-dialogs.h>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/renderer/font/font_awesome.h>
#include <SceneryEditorX/renderer/renderer.h>
#include <SceneryEditorX/scene/entity.h>
#include <SceneryEditorX/scene/scene.h>
#include <SceneryEditorX/scene/view_framing.h>
#include <SceneryEditorX/xplane/xp_datarefs.h>
#include <SceneryEditorX/xplane/xp_facade_authoring.h>
#include <SceneryEditorX/xplane/xp_library_manager.h>
#include <SceneryEditorX/xplane/xp_object.h>
#include <SceneryEditorX/xplane/xp_scene.h>
#include <SceneryEditorX/xplane/xp_terrain_scene.h>
#include <SceneryEditorX/xplane/xp_text.h>

// -------------------------------------------------------

namespace SceneryEditorX::LightingEditor
{
	namespace fs = std::filesystem;
	using VFS::FromUtf8;
	using VFS::ToUtf8;

	namespace
	{
		constexpr const char *LOG_TAG = "Lighting";
		constexpr double RELOAD_DELAY_SECONDS = 0.25;	// After the last edit: a slider drag reloads once it pauses
		constexpr size_t MAX_UNDO = 200;
		constexpr size_t MAX_UNDO_BYTES = size_t(256) << 20;	// Snapshots are whole texts: a large object keeps fewer steps
		constexpr float DUPLICATE_OFFSET = 0.5f;

		struct Snapshot
		{
			std::string text;
			int selected = -1;
			std::string label;
		};

		struct State
		{
			bool active = false;
			bool layoutRequested = false;

			// Waiting for Save / Discard / Cancel: what to do once the unsaved edits are saved or dropped
			PendingAction pending = PendingAction::None;
			fs::path pendingFile;				// Open
			uint64_t pendingPlacement = 0;
			std::function<void()> pendingQuit;	// Quit

			// Kept on entering, put back on leaving
			bool hadRig = false;
			ViewportCamera::Rig rig;
			XPlane::DatarefEnvironment environment;
			bool playing = true;
			bool gridVisible = true;

			// The object
			fs::path file;
			std::string originalText;			// As read from disk: Save checks the disk still holds it
			std::string text;					// With the edits
			XPlane::Obj8Data data;				// text parsed in full
			XPlane::LightDocument document;
			std::vector<XPlane::ResolvedLight> resolved;	// Per document light
			std::shared_ptr<const XPlane::LightCatalog> catalog;
			bool open = false;
			int selected = -1;
			std::vector<Snapshot> undo;
			std::vector<Snapshot> redo;
			uint32_t lastCoalesce = 0;
			std::string status;

			// Where it came from ("Edit Lights"), and a variant to put in its place on leaving
			uint64_t fromPlacement = 0;
			std::string fromItem;
			std::string swapItem;
			std::string swapResource;

			// The stage: the shown asset and the one loading to replace it
			Ref<XPlane::ObjectAsset> shown;
			Ref<XPlane::ObjectAsset> loading;
			double reloadAt = -1.0;
			bool frameWhenShown = false;

			LightState lightState = LightState::On;
			fs::path lastFile;
		};

		State &S()
		{
			static State state;
			return state;
		}

		double Now()
		{
			using namespace std::chrono;
			return duration<double>(steady_clock::now().time_since_epoch()).count();
		}

		/* @brief What each light resolves to against lights.txt. */
		void ResolveLights(State &s)
		{
			s.resolved.assign(s.document.lights.size(), {});
			for (size_t i = 0; i < s.document.lights.size(); ++i)
			{
				if (s.catalog)
					s.catalog->Resolve(XPlane::ToObj8Light(s.document.lights[i]), s.resolved[i]);
			}
		}

		/* @brief Re-reads the document from the text (after an edit, undo, redo or opening). */
		bool Rebuild(State &s, std::string *error)
		{
			XPlane::Obj8Data data;
			data.filePath = s.file;
			std::string parseError;
			if (!XPlane::ParseObj8(s.text, data, &parseError))
			{
				if (error)
					*error = parseError;
				return false;
			}
			XPlane::LightDocument document;
			if (!XPlane::BuildLightDocument(s.text, data, document, &parseError))
			{
				if (error)
					*error = parseError;
				return false;
			}
			s.data = std::move(data);
			s.document = std::move(document);
			ResolveLights(s);
			if (s.selected >= static_cast<int>(s.document.lights.size()))
				s.selected = -1;
			return true;
		}

		/* @brief Drops the oldest undo steps beyond MAX_UNDO or MAX_UNDO_BYTES (the latest one always stays). */
		void TrimUndo(State &s)
		{
			size_t bytes = 0;
			for (const Snapshot &snapshot : s.undo)
				bytes += snapshot.text.size();
			size_t drop = 0;
			while (drop + 1 < s.undo.size() && (s.undo.size() - drop > MAX_UNDO || bytes > MAX_UNDO_BYTES))
				bytes -= s.undo[drop++].text.size();
			s.undo.erase(s.undo.begin(), s.undo.begin() + static_cast<std::ptrdiff_t>(drop));
		}

		/* @brief Replaces the text with an edited one, then reloads the stage's copy a moment later. */
		bool SetText(State &s, std::string text)
		{
			std::string previous = std::move(s.text);
			s.text = std::move(text);
			std::string error;
			if (!Rebuild(s, &error))
			{
				s.text = std::move(previous);
				Rebuild(s, nullptr);
				s.status = "Edit failed: " + error;
				return false;
			}
			s.reloadAt = Now() + RELOAD_DELAY_SECONDS;
			return true;
		}

		bool IsInside(const fs::path &file, const fs::path &folder)
		{
			if (folder.empty())
				return false;
			std::error_code ec;
			const fs::path relative = fs::relative(fs::absolute(file, ec).lexically_normal(), fs::absolute(folder, ec).lexically_normal(), ec);
			if (ec || relative.empty())
				return false;
			const std::string first = ToUtf8(*relative.begin());
			return first != ".." && !relative.is_absolute();
		}

		void ApplyLightState(const LightState state)
		{
			XPlane::DatarefEnvironment &environment = XPlane::Datarefs::GetEnvironment();
			environment.forceLightsOff = state == LightState::Off;
			environment.forceLightsOn = state != LightState::Off;
			environment.steadyLights = state == LightState::On;
			if (state == LightState::Flashing || state == LightState::Custom)
				XPlane::Datarefs::SetPlaying(true);
		}

		/* @brief The light most like `light` in the document, last in file order (where a new one lands after the others). */
		int FindLast(const State &s, const XPlane::EditableLight &light)
		{
			for (int i = static_cast<int>(s.document.lights.size()) - 1; i >= 0; --i)
			{
				const XPlane::EditableLight &candidate = s.document.lights[static_cast<size_t>(i)];
				if (candidate.kind == light.kind && candidate.name == light.name && candidate.args == light.args &&
					std::equal(candidate.position, candidate.position + 3, light.position))
					return i;
			}
			return -1;
		}

		int AddEditable(State &s, const XPlane::EditableLight &light, const std::string &label)
		{
			if (!Edit(label, [&light](XPlane::LightDocument &document)
			{
				document.lights.push_back(light);
				return true;
			}))
				return -1;
			const int index = FindLast(s, light);
			s.selected = index;
			return index;
		}

		/* @brief Puts the variant in the project in place of the object it was opened from (one undoable edit). */
		void ApplyVariantSwap(State &s)
		{
			if (s.swapItem.empty() || s.swapResource.empty())
				return;
			ProjectFile::ProjectDocument *document = EditorProjects::GetDocument();
			ProjectFile::SceneryItem *item = document ? document->FindItem(s.swapItem) : nullptr;
			if (item && item->resource != s.swapResource)
			{
				EditChanges::ChangeSet changes = EditChanges::Begin();
				const ProjectFile::SceneryItem before = *item;
				item->resource = s.swapResource;
				item->library.clear();
				changes.items.push_back({ before, *item });
				EditChanges::Publish(changes);
				EditChanges::Record("Use light variant " + fs::path(s.swapResource).filename().string(), std::move(changes));
				SEDX_CORE_INFO_TAG(LOG_TAG, "Project item {} now uses {}", s.swapItem, s.swapResource);
			}
			s.swapItem.clear();
			s.swapResource.clear();
		}

		void CloseDocument(State &s)
		{
			s.open = false;
			s.file.clear();
			s.originalText.clear();
			s.text.clear();
			s.data = {};
			s.document = {};
			s.resolved.clear();
			s.selected = -1;
			s.undo.clear();
			s.redo.clear();
			s.lastCoalesce = 0;
			s.shown.Reset();
			s.loading.Reset();
			s.reloadAt = -1.0;
			s.fromPlacement = 0;
			s.fromItem.clear();
		}

		/* @brief Opens an OBJ file, dropping the open one (OpenFile() asked first). */
		bool OpenNow(State &s, const fs::path &file, const uint64_t fromPlacement, std::string *error)
		{
			std::string text;
			std::string readError;
			if (!VFS::ReadFile(file, text, &readError))
			{
				s.status = "Could not read " + ToUtf8(file.filename()) + ": " + readError;
				if (error)
					*error = s.status;
				return false;
			}

			const std::string keepSwapItem = s.swapItem;
			const std::string keepSwapResource = s.swapResource;
			CloseDocument(s);
			s.swapItem = keepSwapItem;
			s.swapResource = keepSwapResource;
			s.file = file;
			s.originalText = text;
			s.text = std::move(text);
			s.catalog = XPlane::ObjectAsset::GetLightCatalog(file);
			std::string parseError;
			if (!Rebuild(s, &parseError))
			{
				s.status = "Could not open " + ToUtf8(file.filename()) + ": " + parseError;
				if (error)
					*error = s.status;
				CloseDocument(s);
				return false;
			}
			s.open = true;
			s.lastFile = file;
			s.fromPlacement = fromPlacement;
			s.fromItem = fromPlacement != 0 ? EditorProjects::FindItemForEntity(fromPlacement) : std::string();
			s.reloadAt = Now();
			s.frameWhenShown = true;
			LightingStage::ClearObject();
			s.status = "Opened " + ToUtf8(file.filename()) + ": " + std::to_string(s.document.lights.size()) + " lights";
			if (!s.catalog)
				s.status += " (no lights.txt found: set the X-Plane 12 folder to see named lights)";
			SEDX_CORE_INFO_TAG(LOG_TAG, "{}", s.status);
			return true;
		}
	}

	// Workspace ----------------------------------------------

	bool IsActive()
	{
		return S().active;
	}

	void Enter(EditorContext *context)
	{
		State &s = S();
		if (s.active)
			return;
		if (!Scene::GetActive() || !LightingStage::Create())
		{
			s.status = "No scene to show the stage in";
			return;
		}

		s.hadRig = EditorCamera::GetRig(s.rig);
		s.environment = XPlane::Datarefs::GetEnvironment();
		s.playing = XPlane::Datarefs::IsPlaying();
		s.gridVisible = Renderer::IsGridVisible();

		EditorVisibility::SetStage(LightingStage::GetRoot());
		Renderer::SetGridVisible(true);
		Renderer::SetGroundShown(false);
		ApplyLightState(s.lightState);
		if (context)
			context->selectedEntity = 0;

		s.active = true;
		CancelPending();
		s.layoutRequested = true;
		SEDX_CORE_INFO_TAG(LOG_TAG, "Entered the Lighting Editor");

		if (s.open)
		{
			s.reloadAt = Now();	// The document stayed open: show it again
			s.frameWhenShown = true;
		}
		else if (!s.lastFile.empty())
		{
			OpenFile(s.lastFile);
		}
		else
		{
			EditorCamera::Frame(Point3{ 0.0, 2.0, 0.0 }, 15.0);
		}
	}

	bool Leave(EditorContext *context, const bool force)
	{
		State &s = S();
		if (!s.active)
			return true;
		if (!force && s.open && HasUnsavedChanges())
		{
			s.pending = PendingAction::Leave;
			return false;
		}
		CancelPending();

		ApplyVariantSwap(s);
		if (s.open)
			s.lastFile = s.file;
		CloseDocument(s);	// Unsaved edits are discarded (asked above)

		EditorVisibility::ClearStage();
		LightingStage::Destroy();
		XPlane::Datarefs::GetEnvironment() = s.environment;
		XPlane::Datarefs::SetPlaying(s.playing);
		Renderer::SetGridVisible(s.gridVisible);
		Renderer::SetGroundShown(XPlane::SceneTerrain::IsLoaded());
		if (s.hadRig)
			EditorCamera::SetRig(s.rig);
		if (context)
			context->selectedEntity = 0;

		s.active = false;
		s.layoutRequested = true;
		SEDX_CORE_INFO_TAG(LOG_TAG, "Left the Lighting Editor");
		return true;
	}

	PendingAction GetPendingAction()
	{
		return S().pending;
	}

	void ContinuePending(EditorContext *context)
	{
		State &s = S();
		const PendingAction action = s.pending;
		const fs::path file = s.pendingFile;
		const uint64_t placement = s.pendingPlacement;
		const std::function<void()> quit = s.pendingQuit;
		CancelPending();
		switch (action)
		{
			case PendingAction::Leave:	Leave(context, true); break;
			case PendingAction::Open:	OpenNow(s, file, placement, nullptr); break;
			case PendingAction::Quit:	if (quit) quit(); break;
			case PendingAction::None:	break;
		}
	}

	void CancelPending()
	{
		State &s = S();
		s.pending = PendingAction::None;
		s.pendingFile.clear();
		s.pendingPlacement = 0;
		s.pendingQuit = nullptr;
	}

	bool ConfirmQuit(std::function<void()> quit)
	{
		State &s = S();
		if (!s.active || !HasUnsavedChanges())
			return true;
		s.pending = PendingAction::Quit;
		s.pendingFile.clear();
		s.pendingPlacement = 0;
		s.pendingQuit = std::move(quit);
		return false;
	}

	void Shutdown()
	{
		State &s = S();
		if (s.active)
			Leave(nullptr, true);
		CancelPending();
		CloseDocument(s);
		LightingStage::Destroy();
		s.catalog.reset();
	}

	void Tick(EditorContext *)
	{
		State &s = S();
		if (!s.active)
			return;

		// The stage's copy: swapped in once ready (never blank while the next one loads)
		if (s.loading)
		{
			if (s.loading->IsReady())
			{
				if (LightingStage::Show(s.file, s.loading))
				{
					s.shown = s.loading;
					if (s.frameWhenShown)
					{
						FrameObject();
						s.frameWhenShown = false;
					}
				}
				s.loading.Reset();
			}
			else if (s.loading->HasFailed())
			{
				s.status = "Could not load the object: " + s.loading->GetError();
				SEDX_CORE_ERROR_TAG(LOG_TAG, "{}", s.status);
				s.loading.Reset();
			}
		}
		if (s.open && !s.loading && s.reloadAt >= 0.0 && Now() >= s.reloadAt)
		{
			s.reloadAt = -1.0;
			// The first show uses the file's shared asset (fast when the project has it loaded); edits load private copies
			const bool unedited = s.text == s.originalText && !s.shown;
			s.loading = unedited ? XPlane::ObjectAsset::Request(s.file) : XPlane::ObjectAsset::RequestPrivate(s.file, s.text, s.shown);
		}

		// The terrain scene may load behind the stage: the grid stays (a drawn terrain would hide it)
		Renderer::SetGroundShown(false);
	}

	bool ConsumeLayoutRequest()
	{
		const bool requested = S().layoutRequested;
		S().layoutRequested = false;
		return requested;
	}

	// Document -----------------------------------------------

	bool OpenFile(const fs::path &file, const uint64_t fromPlacement, std::string *error)
	{
		State &s = S();
		if (HasUnsavedChanges())
		{
			// Asked first: Save, Save as Variant, Discard (then it opens) or Cancel
			s.pending = PendingAction::Open;
			s.pendingFile = file;
			s.pendingPlacement = fromPlacement;
			s.pendingQuit = nullptr;
			s.status = ToUtf8(s.file.filename()) + " has unsaved light edits: save or discard them to open " + ToUtf8(file.filename());
			if (error)
				*error = s.status;
			return false;
		}
		return OpenNow(s, file, fromPlacement, error);
	}

	bool OpenLibraryAsset(const std::string &virtualPath, std::string *error)
	{
		const fs::path file = XPlane::LibraryManager::Resolve(virtualPath);
		if (file.empty())
		{
			S().status = "'" + virtualPath + "' isn't in the libraries";
			if (error)
				*error = S().status;
			return false;
		}
		return OpenFile(file, 0, error);
	}

	void BrowseOpen()
	{
		const fs::path start = S().file.empty() ? EditorProjects::GetProjectFolder() : S().file.parent_path();
		const std::vector<std::string> files = pfd::open_file("Open an X-Plane object for the Lighting Editor", ToUtf8(start),
			{ "X-Plane objects (*.obj)", "*.obj", "All files", "*" }).result();
		if (!files.empty())
			OpenFile(FromUtf8(files.front()));
	}

	const XPlane::LightDocument *GetDocument()
	{
		return S().open ? &S().document : nullptr;
	}

	const XPlane::Obj8Data *GetObjectData()
	{
		return S().open ? &S().data : nullptr;
	}

	const XPlane::ResolvedLight *GetResolved(const int light)
	{
		const State &s = S();
		return light >= 0 && static_cast<size_t>(light) < s.resolved.size() ? &s.resolved[static_cast<size_t>(light)] : nullptr;
	}

	std::shared_ptr<const XPlane::LightCatalog> GetCatalog()
	{
		State &s = S();
		if (!s.catalog)
			s.catalog = XPlane::ObjectAsset::GetLightCatalog(s.file);
		return s.catalog;
	}

	const fs::path &GetFile()
	{
		return S().file;
	}

	bool HasUnsavedChanges()
	{
		const State &s = S();
		return s.open && s.text != s.originalText;
	}

	const std::string &GetStatus()
	{
		return S().status;
	}

	int GetSelected()
	{
		return S().selected;
	}

	void Select(const int light)
	{
		State &s = S();
		s.selected = light >= 0 && static_cast<size_t>(light) < s.document.lights.size() ? light : -1;
	}

	bool Edit(const std::string &label, const std::function<bool(XPlane::LightDocument &)> &edit, const uint32_t coalesce)
	{
		State &s = S();
		if (!s.open)
			return false;
		XPlane::LightDocument copy = s.document;
		if (!edit(copy))
			return false;
		std::string out;
		std::string error;
		if (!XPlane::ApplyLightEdits(s.text, copy, out, &error))
		{
			s.status = "Edit failed: " + error;
			return false;
		}
		if (out == s.text)
			return true;

		const bool merge = coalesce != 0 && coalesce == s.lastCoalesce && !s.undo.empty();
		if (!merge)
		{
			s.undo.push_back({ s.text, s.selected, label });
			TrimUndo(s);
		}
		s.redo.clear();
		s.lastCoalesce = coalesce;

		// Lights changed in place (a slider dragged): the object needn't be parsed again
		if (XPlane::UpdateLightsInPlace(s.document, copy, s.data))
		{
			s.text = std::move(out);
			s.document = std::move(copy);
			ResolveLights(s);
			s.reloadAt = Now() + RELOAD_DELAY_SECONDS;
			return true;
		}
		return SetText(s, std::move(out));
	}

	void BreakCoalesce()
	{
		S().lastCoalesce = 0;
	}

	int AddLight(const std::string &catalogName, const float position[3])
	{
		State &s = S();
		const std::shared_ptr<const XPlane::LightCatalog> catalog = GetCatalog();
		const XPlane::LightDefinition *definition = catalog ? catalog->Find(catalogName) : nullptr;
		if (!definition)
		{
			s.status = "'" + catalogName + "' isn't in lights.txt";
			return -1;
		}
		XPlane::EditableLight light;
		light.kind = definition->params.empty() ? XPlane::Obj8Light::Kind::Named : XPlane::Obj8Light::Kind::Param;
		light.name = catalogName;
		std::copy_n(position, 3, light.position);
		if (light.kind == XPlane::Obj8Light::Kind::Param)
			light.args = XPlane::DefaultLightArgs(*definition);
		return AddEditable(s, light, "Add " + catalogName);
	}

	int AddCustomLight(const XPlane::Obj8Light::Kind kind, const float position[3])
	{
		if (kind != XPlane::Obj8Light::Kind::Custom && kind != XPlane::Obj8Light::Kind::SpillCustom)
			return -1;
		XPlane::EditableLight light;
		light.kind = kind;
		std::copy_n(position, 3, light.position);
		light.args = XPlane::DefaultCustomLightArgs(kind);
		return AddEditable(S(), light, kind == XPlane::Obj8Light::Kind::Custom ? "Add custom light" : "Add custom spill");
	}

	bool DeleteLight(const int light)
	{
		State &s = S();
		if (light < 0 || static_cast<size_t>(light) >= s.document.lights.size() || s.document.lights[static_cast<size_t>(light)].readOnly)
			return false;
		const bool done = Edit("Delete light", [light](XPlane::LightDocument &document)
		{
			document.lights.erase(document.lights.begin() + light);
			return true;
		});
		if (done)
			s.selected = -1;
		return done;
	}

	int DuplicateLight(const int light)
	{
		State &s = S();
		if (light < 0 || static_cast<size_t>(light) >= s.document.lights.size() || s.document.lights[static_cast<size_t>(light)].readOnly)
			return -1;
		XPlane::EditableLight copy = s.document.lights[static_cast<size_t>(light)];
		// A new light is never put in an animation group: it goes where the original shows now, in object space
		float world[3];
		if (copy.node >= 0 && GetLightWorld(light, world))
			std::copy_n(world, 3, copy.position);
		copy.position[0] += DUPLICATE_OFFSET;
		copy.node = -1;
		copy.lines.clear();
		copy.lods.clear();
		return AddEditable(s, copy, "Duplicate light");
	}

	bool Undo()
	{
		State &s = S();
		if (s.undo.empty())
			return false;
		Snapshot snapshot = std::move(s.undo.back());
		s.undo.pop_back();
		s.redo.push_back({ s.text, s.selected, snapshot.label });
		s.selected = snapshot.selected;
		s.lastCoalesce = 0;
		return SetText(s, std::move(snapshot.text));
	}

	bool Redo()
	{
		State &s = S();
		if (s.redo.empty())
			return false;
		Snapshot snapshot = std::move(s.redo.back());
		s.redo.pop_back();
		s.undo.push_back({ s.text, s.selected, snapshot.label });
		s.selected = snapshot.selected;
		s.lastCoalesce = 0;
		return SetText(s, std::move(snapshot.text));
	}

	bool CanUndo()
	{
		return !S().undo.empty();
	}

	bool CanRedo()
	{
		return !S().redo.empty();
	}

	std::string GetUndoLabel()
	{
		return S().undo.empty() ? std::string() : S().undo.back().label;
	}

	std::string GetRedoLabel()
	{
		return S().redo.empty() ? std::string() : S().redo.back().label;
	}

	// Lights state -------------------------------------------

	LightState GetLightState()
	{
		return S().lightState;
	}

	void SetLightState(const LightState state)
	{
		State &s = S();
		s.lightState = state;
		if (s.active)
			ApplyLightState(state);
		if (state != LightState::Custom)
		{
			if (XPlane::XPlaneObjectComponent *object = LightingStage::GetObjectComponent())
				object->datarefOverrides.clear();
		}
	}

	// Saving -------------------------------------------------

	std::string GetSaveInPlaceBlocker()
	{
		const State &s = S();
		if (!s.open)
			return "No object is open";
		const fs::path project = EditorProjects::GetDocument() ? EditorProjects::GetProjectFolder() : fs::path();
		if (project.empty())
			return "Open the project this object belongs to: only a project's own files are saved in place (Save as Variant copies it)";
		if (!IsInside(s.file, project))
			return "This object isn't one of the open project's files: Save as Variant puts a copy, with its textures, into the project";
		const fs::path install = XPlane::LibraryManager::GetInstallPath();
		if (!install.empty() && IsInside(s.file, install / "Resources"))
			return "X-Plane's own files are never written";
		return {};
	}

	bool CanSaveInPlace()
	{
		return GetSaveInPlaceBlocker().empty();
	}

	bool Save(std::string *error)
	{
		State &s = S();
		const auto fail = [&s, error](std::string message)
		{
			s.status = std::move(message);
			if (error)
				*error = s.status;
			return false;
		};
		if (const std::string blocker = GetSaveInPlaceBlocker(); !blocker.empty())
			return fail(blocker);

		std::string disk;
		if (!VFS::ReadFile(s.file, disk))
			return fail("Could not read " + ToUtf8(s.file.filename()) + " back to check it");
		if (disk != s.originalText)
			return fail(ToUtf8(s.file.filename()) + " changed on disk since it was opened: open it again (your edits would overwrite those changes)");
		std::string writeError;
		if (!VFS::WriteFileAtomic(s.file, s.text, &writeError))
			return fail("Could not save " + ToUtf8(s.file.filename()) + ": " + writeError);

		s.originalText = s.text;
		const uint32_t reloaded = XPlane::SceneObjects::ReloadFile(s.file);
		s.status = "Saved " + ToUtf8(s.file.filename()) + (reloaded > 0 ? " (" + std::to_string(reloaded) + " placements reloaded)" : std::string());
		SEDX_CORE_INFO_TAG(LOG_TAG, "{}", s.status);
		return true;
	}

	bool SaveVariant(std::string stem, const bool usePlacement, std::string *error, const fs::path &targetFolder)
	{
		State &s = S();
		const auto fail = [&s, error](std::string message)
		{
			s.status = std::move(message);
			if (error)
				*error = s.status;
			return false;
		};
		if (!s.open)
			return fail("No object is open");
		if (stem.size() > 4 && XPlane::ToLower(stem.substr(stem.size() - 4)) == ".obj")
			stem.resize(stem.size() - 4);
		// A name every platform can use (the VFS rules: no folders, reserved names, trailing dots...)
		std::string problem = VFS::CheckPortableName(stem);
		if (problem.empty())
			problem = VFS::CheckPortableName(stem + ".obj");
		if (!problem.empty())
			return fail("Choose another name for the variant: " + problem);

		const fs::path project = EditorProjects::GetDocument() ? EditorProjects::GetProjectFolder() : fs::path();
		fs::path written;
		if (CanSaveInPlace())
		{
			// The project's own object: the copy goes beside it and shares its textures
			written = s.file.parent_path() / FromUtf8(stem + ".obj");
			// Spelled differently is the same file on Windows and macOS (and in X-Plane there): no twin on Linux either
			if (const std::optional<fs::path> existing = VFS::FindCaseInsensitive(written))
				return fail(ToUtf8(existing->filename()) + " already exists next to it: choose another name");
			std::string writeError;
			if (!VFS::WriteFileAtomic(written, s.text, &writeError))
				return fail("Could not save the variant: " + writeError);
		}
		else
		{
			fs::path folder = !targetFolder.empty() ? targetFolder : project.empty() ? fs::path() : project / "objects";
			if (folder.empty())
			{
				const std::string chosen = pfd::select_folder("Choose a folder for the variant (its textures are copied there too)", ToUtf8(s.file.parent_path())).result();
				if (chosen.empty())
					return fail("Save as Variant cancelled");
				folder = FromUtf8(chosen);
			}
			XPlane::FacadeFileCopy report;
			std::string copyError;
			if (!XPlane::CopyObjectWithTextures(s.text, s.file, folder, stem, written, &report, &copyError))
				return fail("Could not save the variant: " + copyError);
			for (const std::string &kept : report.kept)
				SEDX_CORE_WARN_TAG(LOG_TAG, "Variant {}: '{}' wasn't found next to the original, kept as named", ToUtf8(written.filename()), kept);
		}

		// The placement it came from uses the variant on leaving, when the project can name it (inside its folder)
		bool placementKept = false;
		if (usePlacement && !s.fromItem.empty())
		{
			std::error_code ec;
			const fs::path relative = !project.empty() && IsInside(written, project) ? fs::relative(written, project, ec) : fs::path();
			if (!ec && !relative.empty())
			{
				s.swapItem = s.fromItem;
				s.swapResource = ToUtf8(relative.generic_path());	// '/' separators, a '\' in a POSIX name kept
			}
			else
			{
				// Not an earlier variant either: the newest choice was this one
				s.swapItem.clear();
				s.swapResource.clear();
				placementKept = true;
				SEDX_CORE_WARN_TAG(LOG_TAG, "The variant {} isn't inside the project folder: the placement keeps its object",
					ToUtf8(written.filename()));
			}
		}

		// Editing goes on in the variant
		const uint64_t fromPlacement = s.fromPlacement;
		const std::string fromItem = s.fromItem;
		OpenNow(s, written, fromPlacement, nullptr);	// Saved: nothing to ask about
		s.fromItem = fromItem;
		s.status = "Saved the variant " + ToUtf8(written.filename());
		if (!s.swapItem.empty())
			s.status += " (it replaces the placement when you leave)";
		else if (placementKept)
			s.status += " (it's outside the project folder, so the placement keeps its object)";
		SEDX_CORE_INFO_TAG(LOG_TAG, "{}", s.status);
		return true;
	}

	bool CameFromProjectItem()
	{
		return !S().fromItem.empty();
	}

	std::string SuggestVariantStem()
	{
		const State &s = S();
		return s.file.empty() ? std::string("variant_lit") : ToUtf8(s.file.stem()) + "_lit";
	}

	// Stage --------------------------------------------------

	uint64_t GetStageObject()
	{
		return LightingStage::GetObject();
	}

	bool GetNodeWorld(const int node, xMath::Matrix &out)
	{
		const uint64_t object = LightingStage::GetObject();
		const XPlane::XPlaneObjectComponent *component = LightingStage::GetObjectComponent();
		if (object == 0 || !component)
			return false;
		uint64_t id = object;
		if (node >= 0)
		{
			if (static_cast<size_t>(node) >= component->nodeEntities.size())
				return false;
			id = component->nodeEntities[static_cast<size_t>(node)];
		}
		const Entity entity = Scene::TryGetEntityWithUUID(UUID(id));
		if (!entity)
			return false;
		out = entity.GetMatrix();
		return true;
	}

	bool GetLightWorld(const int light, float out[3])
	{
		const State &s = S();
		if (light < 0 || static_cast<size_t>(light) >= s.document.lights.size())
			return false;
		const XPlane::EditableLight &editable = s.document.lights[static_cast<size_t>(light)];
		xMath::Matrix world;
		if (!GetNodeWorld(editable.node, world) && !GetNodeWorld(-1, world))
			return false;
		const float *p = editable.position;
		out[0] = p[0] * world.m00 + p[1] * world.m10 + p[2] * world.m20 + world.m30;
		out[1] = p[0] * world.m01 + p[1] * world.m11 + p[2] * world.m21 + world.m31;
		out[2] = p[0] * world.m02 + p[1] * world.m12 + p[2] * world.m22 + world.m32;
		return true;
	}

	bool GetObjectBounds(float min[3], float max[3])
	{
		const State &s = S();
		if (!s.shown || !s.shown->IsReady())
			return false;
		std::copy_n(s.shown->GetBoundsMin(), 3, min);
		std::copy_n(s.shown->GetBoundsMax(), 3, max);
		return true;
	}

	void FrameObject()
	{
		float min[3];
		float max[3];
		ViewFraming::Box box;
		if (GetObjectBounds(min, max))
			box.Add({ min[0], min[1], min[2] }, { max[0], max[1], max[2] });
		for (size_t i = 0; i < S().document.lights.size(); ++i)
		{
			float world[3];
			if (GetLightWorld(static_cast<int>(i), world))
				box.Add(ViewFraming::Point{ world[0], world[1], world[2] });
		}
		if (!box.IsValid())
			return;
		box.Inflate(4.0);
		EditorCamera::Frame(box);
	}

	void RegisterCommands()
	{
		EditorCommands::Register({ "lighting.editor", "Lighting Editor", SEDX_ICON_LIGHTBULB_O, "",
			"View and edit an X-Plane object's lights on a blank stage: lights.txt's lights, their reach and beams, saved into the object or a variant",
			nullptr, [](EditorContext *) { return IsActive(); },
			[](EditorContext *context)
			{
				if (IsActive())
					Leave(context);
				else
					Enter(context);
			} });
		EditorCommands::Register({ "lighting.open", "Open Object...", SEDX_ICON_FOLDER_OPEN, "", "Open an X-Plane object (.obj) in the Lighting Editor",
			nullptr, nullptr,
			[](EditorContext *context)
			{
				Enter(context);
				BrowseOpen();
			} });
		EditorCommands::Register({ "lighting.save", "Save Lights", SEDX_ICON_FLOPPY_O, "",
			"Write the light edits into the object (only a project's own files are saved in place)",
			[](EditorContext *) { return IsActive() && CanSaveInPlace() && HasUnsavedChanges(); }, nullptr,
			[](EditorContext *) { Save(); } });
		EditorCommands::Register({ "lighting.edit_selected", "Edit Lights", SEDX_ICON_LIGHTBULB_O, "",
			"Open the selected X-Plane object in the Lighting Editor",
			[](EditorContext *context)
			{
				return context && context->selectedEntity != 0 && XPlane::SceneObjects::FindObject(context->selectedEntity) != nullptr;
			},
			nullptr,
			[](EditorContext *context)
			{
				uint64_t root = 0;
				const XPlane::XPlaneObjectComponent *object = context ? XPlane::SceneObjects::FindObject(context->selectedEntity, &root) : nullptr;
				if (!object || !object->asset)
					return;
				const fs::path file = object->asset->GetPath();
				Enter(context);
				OpenFile(file, root);
			} });
	}
}

// -------------------------------------------------------
