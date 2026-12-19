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
 * library_layout.h
 * -------------------------------------------------------
 * Created: 19/12/2026
 * -------------------------------------------------------
 */
#pragma once

// -------------------------------------------------------

namespace SceneryEditorX::LibraryLayout
{
	/**
	 * How the X-PLANE LIBRARY's Assets tab shares its space between the asset list and the details pane (#152). Sizes
	 * are pixels; the minimums are at 100 % UI scale and multiplied by the scale. Standard library only.
	 */

	/** @brief The narrowest the asset list gets side by side; the splitter stops there. */
	inline constexpr float LIST_MIN_WIDTH = 260.0f;
	/** @brief The narrowest the details pane gets side by side; the splitter stops there. */
	inline constexpr float DETAILS_MIN_WIDTH = 240.0f;
	/** @brief The shortest the asset list gets when stacked. */
	inline constexpr float LIST_MIN_HEIGHT = 120.0f;
	/** @brief The shortest the details pane gets when stacked. */
	inline constexpr float DETAILS_MIN_HEIGHT = 200.0f;
	/** @brief Taller than wide by more than this, the space stacks even when both panes would fit side by side. */
	inline constexpr float STACK_ASPECT = 1.5f;

	/**
	 * @brief True when the details (and the preview) go under the list instead of beside it: when the two panes don't
	 * both fit their minimum widths side by side, or the space is much taller than wide (a side dock).
	 * @param width The width the list and details share.
	 * @param height The height the list and details share.
	 * @param scale The UI scale (ImGuiStyle::FontScaleDpi).
	 * @param itemSpacing The horizontal gap between the two panes (ImGuiStyle::ItemSpacing.x).
	 * @return True for the stacked layout.
	 */
	[[nodiscard]] constexpr bool IsStacked(const float width, const float height, const float scale, const float itemSpacing)
	{
		const float sideBySide = (LIST_MIN_WIDTH + DETAILS_MIN_WIDTH) * scale + itemSpacing;
		return width < sideBySide || height > width * STACK_ASPECT;
	}
}

// -------------------------------------------------------
