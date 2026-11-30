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
 * lighting_overlay.h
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

namespace SceneryEditorX::LightingOverlay
{
	/**
	 * The Lighting Editor's viewport (issue #110): a debug view of the open object's lights drawn over the image (an
	 * icon where each light sits, its spill's reach and falloff as a sphere or a cone, a directional sprite's beam, the
	 * sprite's size at this distance), picking lights by their icons, the move gizmo on the selected light, and drops
	 * of lights.txt lights (onto the object's surface under the cursor) and of library objects (opened for editing).
	 */

	/* @brief Drag-and-drop payload of a lights.txt light: its name, NUL-terminated (the LIGHT LIBRARY's rows). */
	inline constexpr const char *LIGHT_PAYLOAD = "SEDX_XP_LIGHT";

	/* @brief What the overlay draws (workspace toolbar toggles). */
	struct Options
	{
		bool icons = true;
		bool reach = true;		// Spill reach + falloff
		bool beams = true;		// Directional sprites' cones
		bool sprites = true;	// Sprite size outlines
		bool allLights = false;	// Shapes of every light, not just the selected one (a busy object's reach spheres hide it)
	};
	Options &GetOptions();

	/**
	 * @brief Viewport input while the workspace is active, before the image's input item: the gizmo on the selected
	 * light, clicks on light icons (select), a click on nothing (deselect).
	 * @return True when the overlay has the mouse (the image's own input item is left out).
	 */
	bool OnViewportGui(EditorContext *context, const ViewportView &view, bool allowInput);

	/* @brief Draws the overlay (after the image's input item), then the gizmo. */
	void Draw(const ViewportView &view);

	/**
	 * @brief Takes a drop on the image (call between ImGui::BeginDragDropTarget / EndDragDropTarget while the workspace
	 * is active): a light lands on the object's surface under the cursor, an X-Plane library object opens in the editor.
	 */
	void AcceptDrop(const ViewportView &view);

	/**
	 * @brief Where the ray under a screen position meets the shown object's triangles (in their current pose), else the
	 * ground plane y = 0. False when it meets neither.
	 */
	bool ScreenToSurface(const ViewportView &view, const ImVec2 &screen, float out[3]);

	/* @brief The light whose icon is under a screen position (-1 for none). */
	int HitTest(const ViewportView &view, const ImVec2 &screen);

	/* @brief The Lighting Editor's part of Edit > Preferences (Interface): the light icon's size. True when it changed. */
	bool DrawPreferences();
}

// -------------------------------------------------------
