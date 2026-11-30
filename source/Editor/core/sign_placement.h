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
 * sign_placement.h
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include "viewport_view.h"
#include <cstdint>
#include <optional>
#include <string>

// -------------------------------------------------------

namespace SceneryEditorX
{
	struct EditorContext;

	namespace XPlane
	{
		class AirportDocument;
	}
}

namespace SceneryEditorX::SignPlacement
{
	/**
	 * How the SIGN EDITOR's sign reaches the open airport (apt.dat row 20), one undo step each:
	 *
	 *   Place in scene         Arm(): the next left click on the ground in the viewport adds the sign there, facing
	 *                          the way the camera looks (its front is read by someone looking along the view), then
	 *                          selects it. While armed the viewport's tools don't see left clicks (no pick, box or
	 *                          gizmo); the camera keeps its buttons, wheel and keys. A click above the horizon adds
	 *                          nothing and stays armed. Esc (EditorTools::Escape), a right click without a drag or the
	 *                          button again cancel. One sign per arm.
	 *   Update selected sign   UpdateSign(): a text and size written into a sign (position and heading kept), the row
	 *                          rebuilt.
	 *
	 * State lives here, not in the panel, like the other viewport tools. Main thread only.
	 */

	/* @brief A sign the viewport added for an armed placement, for the panel that armed it. */
	struct PlacedSign
	{
		const XPlane::AirportDocument *document = nullptr;	/* The airport document it was added to */
		std::string airportId;
		uint32_t index = 0;									/* Its row among the airport's signs */
		std::string text;
		int size = 2;
	};

	/**
	 * @brief The next left click on the ground adds this sign. Armed again, it takes the new text and size and stays
	 * armed (the panel keeps it current as the sign is edited). Forgets an earlier PlacedSign nobody took.
	 * @param text X-Plane sign text as it is written to apt.dat (WriteSignText's).
	 * @param size apt.dat size code, 1 to 5.
	 */
	void Arm(std::string text, int size);

	/* @brief Disarms without adding anything. */
	void Cancel();

	[[nodiscard]] bool IsArmed();

	/**
	 * @brief Viewport hook, from EditorTools::BeginViewport before the tools: while armed and the image is hovered,
	 * takes left clicks; one on the ground adds the sign (Alt + left stays the camera's). Every frame it also selects
	 * a sign AddSign added, once the scene draws it.
	 * @return True when it took the mouse this frame: the press it took, until the button is let go.
	 */
	bool HandleViewport(EditorContext *context, const ViewportView &view, bool imageHovered);

	/* @brief The viewport's help line while armed (translated); empty when not armed. */
	[[nodiscard]] std::string GetHint();

	/**
	 * @brief Adds a sign after the open airport's other signs as one undo step ("Add sign"), and selects it once the
	 * scene has built it (on a later frame).
	 * @param heading True degrees a viewer of the sign's front looks along (apt.dat row 20's heading).
	 * @return False without an open airport.
	 */
	bool AddSign(EditorContext *context, double latitude, double longitude, float heading, const std::string &text,
		int size);

	/**
	 * @brief Writes a text and size into a sign of the open airport (heading and position kept) as one undo step
	 * ("Edit sign"); that row is rebuilt. Nothing is recorded when the row holds them already.
	 * @return False when the open airport has no such sign.
	 */
	bool UpdateSign(uint32_t index, const std::string &text, int size);

	/* @brief The sign the last armed placement added, once. */
	[[nodiscard]] std::optional<PlacedSign> TakePlaced();
}

// -------------------------------------------------------
