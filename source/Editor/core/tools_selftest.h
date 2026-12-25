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
 * tools_selftest.h
 * -------------------------------------------------------
 * Created: 19/10/2026
 * -------------------------------------------------------
 */
#pragma once
#include "viewport_view.h"

// -------------------------------------------------------

namespace SceneryEditorX
{
	struct EditorContext;
}

namespace SceneryEditorX::ToolsSelfTest
{
	/**
	 * --tools-selftest: once the scene has settled, drives the viewport tools the way a user would and checks what
	 * they did, logging PASS / FAIL lines (tag "SelfTest"): GPU picking (the pick ids under sampled pixels belong to
	 * objects drawn there), moving / turning project items, objects and airport rows through the gizmo's code path,
	 * node edits, delete, and undo / redo of each (restoring the data bit for bit where the data is geographic).
	 * It ends with something selected, so a frame capture shows the outline. For verification runs without input.
	 */

	void Enable();
	bool IsEnabled();

	/**
	 * @brief --tools-selftest-showcase: after the checks, frames an airport pavement edited as a B-spline (control
	 * polygon) beside a bezier shape with a selected smooth node (handles), holds that for a while so a frame capture
	 * shows the node tool's drawing, then undoes it all.
	 */
	void EnableShowcase();

	/**
	 * @brief --facade-showcase: the facade tests' facades stay selected with the facade tool's wall labels, the quad
	 * menu open on the sidewalk for 1200 frames, then the hotbox for 1200 (for RenderDoc captures); then it is all undone.
	 */
	void EnableFacadeShowcase();

	/**
	 * @brief --gizmo-selftest: only the gizmo checks, driven with a scripted mouse the way a user drags: hover a handle
	 * (it lights up), press, drag, release, then compare what moved with what the cursor's path says it should be (an
	 * object along X, turned on the Y ring, a drag cancelled with Esc, a polygon scaled along X, two pavement nodes
	 * moved and turned by W / E after picking them with V), undoing each. --gizmo-showcase then holds each gizmo
	 * (hovered or mid-drag) for a few seconds, logging "Gizmo showcase: <name>" as each one starts, for screenshots.
	 */
	void EnableGizmoTests(bool showcase);

	/**
	 * @brief --sign-selftest: only the SIGN EDITOR's ways into the scene (SignPlacement), on the open airport: a sign
	 * added at the middle of the view (its row, heading, position and the scene's entity for it), undo / redo, the new
	 * sign selected, placement clicks with a scripted mouse (in the sky: nothing; on the ground: the armed sign, then
	 * disarmed), Esc cancelling only the placement, and Update selected sign with its undo (bit for bit). Then signs
	 * drawn with a sign kit (the airport's default kit from --sign-kit, else a made-up kit written to a temporary
	 * folder and set as the default in memory): the added sign as the kit's merged object and supports mapped back to
	 * its row, moved and turned without a rebuild, a text edit rebuilding only that sign, a sign the kit can't show as
	 * the invalid marker, hide / lock / isolate of the sign and the Signs group. Everything it adds is undone at the
	 * end and the kits are put back.
	 */
	void EnableSignTests();

	/** @brief Runs only the airport traffic checks (--traffic-selftest); they are part of the whole run too. */
	void EnableTrafficTests();

	/* @brief Once per frame from the viewport, after the tools. */
	void Tick(EditorContext *context, const ViewportView &view, float renderWidth, float renderHeight);
}

// -------------------------------------------------------
