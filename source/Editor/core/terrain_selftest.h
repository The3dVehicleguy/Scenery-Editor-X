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
 * terrain_selftest.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once

// -------------------------------------------------------

namespace SceneryEditorX
{
	struct EditorContext;
	struct ViewportView;
}

namespace SceneryEditorX::TerrainSelfTest
{
	/**
	 * --terrain-selftest (issue #146): drives the terrain edit areas of the open project (--project, --new-airport-project,
	 * --new-scenery-project) the way a user would and checks what they did to the terrain shown, logging PASS / FAIL lines
	 * (tag "SelfTest") and a summary: an area around the project's place loads its terrain and notes its tile, ground is
	 * raised and leveled, layers are hidden, locked and reordered, every step undoes and redoes to the very same heights,
	 * the overlays know the terrain, an area is drawn and reshaped with a scripted mouse, and the edited tile is written as
	 * a mesh pack into a temporary folder. All of it is undone at the end. The editor stays open afterwards.
	 */
	void Enable();
	bool IsEnabled();

	/**
	 * @brief --terrain-showcase: no checks, only an area around the project's place, raised by 150 ft, selected and framed,
	 * for captures of the terrain's overlays (--terrain-overlay) and the panel.
	 */
	void EnableShowcase();

	/** @brief Once per frame, with the viewport's view, after the tools have handled it. */
	void Tick(EditorContext *context, const ViewportView &view);
}

// -------------------------------------------------------
