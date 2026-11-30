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
 * lighting_workspace_ui.h
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include "viewport_view.h"

// -------------------------------------------------------

namespace SceneryEditorX
{
	struct EditorContext;
}

namespace SceneryEditorX::LightingWorkspaceUI
{
	/**
	 * The Lighting Editor workspace's own UI around its panels (issue #110): the toolbar over the viewport (open, save,
	 * variants, the light states, overlay toggles, the ground, leaving), its two dialogs (unsaved edits on leaving, Save
	 * as Variant) and its keys while it is active.
	 */

	/* @brief The toolbar along the top of the viewport image (call after the overlay). */
	void DrawViewportToolbar(EditorContext *context, const ViewportView &view);

	/* @brief The Save as Variant and unsaved-edits dialogs (once per frame, with the editor's other modals). */
	void DrawModals(EditorContext *context);

	/* @brief Opens the Save as Variant dialog. */
	void RequestSaveVariant();

	/**
	 * @brief The workspace's keys while it is active, in place of the scene's: Ctrl+Z / Ctrl+Y its undo, Delete the
	 * selected light, Esc no light selected, F frames the object, Ctrl+S saves (or asks for a variant).
	 */
	void HandleShortcuts(EditorContext *context);
}

// -------------------------------------------------------
