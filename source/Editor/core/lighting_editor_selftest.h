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
 * lighting_editor_selftest.h
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#pragma once

// -------------------------------------------------------

namespace SceneryEditorX
{
	struct EditorContext;
}

namespace SceneryEditorX::LightingSelfTest
{
	/**
	 * --lighting-selftest (issue #110): drives the Lighting Editor the way a user would on an OBJ it writes into a
	 * temporary pack (two LODs, a named light repeated in both, a parameterized light in an animation group, CRLF lines)
	 * and checks what it did, logging PASS / FAIL lines (tag "SelfTest") and a summary: entering stages the scene and
	 * leaves the project's hidden state and modified flag alone, the object shows on the stage without joining the
	 * project, an added light goes into both LODs, a move moves it and undoes bit for bit, leaving while a reload is in
	 * flight restores everything, a variant keeps every line but the lights, and the Off / On states switch the sprites.
	 * Run it with or without a project open. The editor stays open afterwards.
	 */
	void Enable();
	bool IsEnabled();

	/* @brief Once per frame on the main thread, after LightingEditor::Tick(). */
	void Tick(EditorContext *context);
}

// -------------------------------------------------------
