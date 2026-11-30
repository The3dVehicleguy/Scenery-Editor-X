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
 * lighting_editor.h
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <xMath/includes/matrix.h>
#include <SceneryEditorX/xplane/xp_light_edit.h>
#include <SceneryEditorX/xplane/xp_lights.h>
#include <SceneryEditorX/xplane/xp_obj8.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	struct EditorContext;
}

namespace SceneryEditorX::LightingEditor
{
	/**
	 * The Lighting Editor (Plugins > Lighting Editor, issue #110): a workspace for an X-Plane object's lights. Entering
	 * it hides the scene (the open project stays loaded: EditorVisibility::SetStage), shows a blank lit stage with the
	 * grid, turns lights on and keeps the camera, environment and clock to put back on leaving.
	 *
	 * The object being edited is held as its OBJ text: every edit rewrites only its light lines (XPlane::ApplyLightEdits),
	 * and the result loads in the background as a private copy (ObjectAsset::RequestPrivate) that replaces the shown one
	 * once ready, so the stage draws exactly what saving would write. Undo / redo keep the text. Save writes it back
	 * (files of the open project only); Save as Variant writes a copy, with textures copied for other packs' objects.
	 * Main thread only.
	 */

	enum class LightState : uint8_t
	{
		Off,		// Lights off (as by day)
		On,			// Lights on, flashing held at full brightness
		Flashing,	// Lights on, flashing and sequenced as X-Plane runs them
		Custom		// Flashing, with the object's datarefs set by hand (the stage's own overrides)
	};

	// Workspace ----------------------------------------------

	[[nodiscard]] bool IsActive();

	/* @brief Enters the workspace (reopening the file last edited this session). */
	void Enter(EditorContext *context);

	/**
	 * @brief Leaves the workspace, putting back what entering kept. With unsaved edits and !force it asks first
	 * (GetPendingAction() == PendingAction::Leave) and returns false.
	 */
	bool Leave(EditorContext *context, bool force = false);

	/* @brief What waits for Save / Discard / Cancel because the object has unsaved edits (the workspace UI asks). */
	enum class PendingAction : uint8_t
	{
		None,
		Leave,	// Leaving the workspace
		Open,	// Opening another object (Open, a library drop, Edit Lights)
		Quit	// Quitting the editor
	};

	[[nodiscard]] PendingAction GetPendingAction();

	/* @brief Goes on with the waiting action, dropping the unsaved edits (none after a Save). */
	void ContinuePending(EditorContext *context);

	/* @brief Drops the waiting action: the edits stay. */
	void CancelPending();

	/**
	 * @brief Quitting the editor: true when it may go now (no unsaved light edits). Otherwise asks first
	 * (PendingAction::Quit) and returns false; `quit` runs once the edits are saved or discarded, not on Cancel.
	 */
	bool ConfirmQuit(std::function<void()> quit);

	/* @brief Leaves without asking and releases everything (editor shutdown, before the renderer goes). */
	void Shutdown();

	/* @brief Once per frame on the main thread: starts / finishes the private copy's reloads and swaps it onto the stage. */
	void Tick(EditorContext *context);

	/* @brief A request to (re)build the workspace's dock layout, taken once (the editor layer builds it). */
	bool ConsumeLayoutRequest();

	// Document -----------------------------------------------

	/**
	 * @brief Opens an OBJ file. fromPlacement: the project placement it came from ("Edit Lights"), 0 for none. With
	 * unsaved edits it asks first (PendingAction::Open) and returns false; discarding them opens it.
	 */
	bool OpenFile(const std::filesystem::path &file, uint64_t fromPlacement = 0, std::string *error = nullptr);

	/* @brief Opens a library asset by its virtual path (lib/...). */
	bool OpenLibraryAsset(const std::string &virtualPath, std::string *error = nullptr);

	/* @brief A file dialog for an OBJ, then OpenFile(). */
	void BrowseOpen();

	/* @brief The light document, nullptr while no object is open. */
	const XPlane::LightDocument *GetDocument();

	/* @brief The open object parsed in full (its vertices kept: what drops are cast against), nullptr when none. */
	const XPlane::Obj8Data *GetObjectData();

	/* @brief What a light resolved to against lights.txt (nullptr for an index out of range). */
	const XPlane::ResolvedLight *GetResolved(int light);

	/* @brief lights.txt (nullptr when no install has one). */
	std::shared_ptr<const XPlane::LightCatalog> GetCatalog();

	[[nodiscard]] const std::filesystem::path &GetFile();
	[[nodiscard]] bool HasUnsavedChanges();
	[[nodiscard]] const std::string &GetStatus();

	/* @brief The selected light (-1 for none). */
	[[nodiscard]] int GetSelected();
	void Select(int light);

	/**
	 * @brief Edits the document: `edit` changes a copy (return false to cancel), which is written into the text and
	 * reloaded. One undo step, or merged into the last one when `coalesce` matches the last edit's (dragging a slider).
	 */
	bool Edit(const std::string &label, const std::function<bool(XPlane::LightDocument &)> &edit, uint32_t coalesce = 0);

	/* @brief The next Edit() starts a new undo step whatever its coalesce key (a slider was let go). */
	void BreakCoalesce();

	/* @brief Adds a lights.txt light (LIGHT_NAMED, or LIGHT_PARAM with default arguments) at an object-space position. */
	int AddLight(const std::string &catalogName, const float position[3]);

	/* @brief Adds a LIGHT_CUSTOM / LIGHT_SPILL_CUSTOM light. */
	int AddCustomLight(XPlane::Obj8Light::Kind kind, const float position[3]);

	bool DeleteLight(int light);

	/* @brief A copy half a meter along +X, selected. */
	int DuplicateLight(int light);

	bool Undo();
	bool Redo();
	[[nodiscard]] bool CanUndo();
	[[nodiscard]] bool CanRedo();
	[[nodiscard]] std::string GetUndoLabel();
	[[nodiscard]] std::string GetRedoLabel();

	// Lights state -------------------------------------------

	[[nodiscard]] LightState GetLightState();
	void SetLightState(LightState state);

	// Saving -------------------------------------------------

	/* @brief True when Save can write the file in place: it is inside the open project's folder. */
	[[nodiscard]] bool CanSaveInPlace();

	/* @brief Why Save is off (empty when CanSaveInPlace()). */
	[[nodiscard]] std::string GetSaveInPlaceBlocker();

	/* @brief Writes the edits into the file (the disk must still hold the text it was opened from); its placements reload. */
	bool Save(std::string *error = nullptr);

	/**
	 * @brief Writes the edited object as <stem>.obj: next to it for the project's own files, else into the project's
	 * objects/ folder with its textures copied (a folder dialog without a project). Editing goes on in the variant.
	 * @param usePlacement Use the variant for the placement the editor was opened from, as one project edit when the
	 * workspace closes.
	 * @param folder Where a variant of another pack's object goes instead of the project's objects/ folder or a folder
	 * dialog (scripted runs, the self-test). Ignored for the project's own files.
	 */
	bool SaveVariant(std::string stem, bool usePlacement, std::string *error = nullptr, const std::filesystem::path &folder = {});

	/* @brief The placement the object was opened from is a project item (the variant can replace it). */
	[[nodiscard]] bool CameFromProjectItem();

	/* @brief A suggested variant name ("<stem>_lit"). */
	[[nodiscard]] std::string SuggestVariantStem();

	// Stage --------------------------------------------------

	/* @brief The stage placement's root UUID (0 while the object hasn't shown yet). */
	[[nodiscard]] uint64_t GetStageObject();

	/* @brief The world transform of an animation group of the shown object (-1: the object's root). */
	bool GetNodeWorld(int node, xMath::Matrix &out);

	/* @brief A light's world position (its first copy, through its animation group's current pose). */
	bool GetLightWorld(int light, float out[3]);

	/* @brief The object's static bounds in world space. */
	bool GetObjectBounds(float min[3], float max[3]);

	/* @brief Moves the camera to frame the object. */
	void FrameObject();

	/* @brief Registers lighting.* commands (the Plugins menu and the workspace toolbar run them). */
	void RegisterCommands();
}

// -------------------------------------------------------
