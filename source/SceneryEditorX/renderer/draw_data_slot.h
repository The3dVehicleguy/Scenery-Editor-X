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
 * draw_data_slot.h
 * -------------------------------------------------------
 * Created: 14/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <cstdint>
#include <optional>

// -------------------------------------------------------

namespace SceneryEditorX
{
	/**
	 * @brief The buffer index of the first entry of the draw-data region a frame writes (Renderer::Tick).
	 *
	 * The frames in flight take turns over regions of the draw-data buffer, by the renderer's resource index. Renderer::Tick
	 * picks the frame's region once, before the frame's first draw call, and every view the frame draws writes that one
	 * region: the main view from its first entry, then each extra view (Renderer::RenderExtraViews) after the entries
	 * before it. Tick advances the resource index between the main view and the extra views, so a region worked out again
	 * from the index there is another frame's: the one the frame before this one wrote, which may still be on the GPU.
	 *
	 * @param resourceIndex The renderer's resource index when the frame began.
	 * @param capacity The region's entries.
	 * @return The buffer index of the region's first entry.
	 */
	[[nodiscard]] constexpr uint32_t DrawDataRegionStart(const uint32_t resourceIndex, const uint32_t capacity)
	{
		return resourceIndex * capacity;
	}

	/**
	 * @brief Which entry of this frame's draw-data region holds a draw call's world matrix (Renderer::GetDrawCallWorld).
	 *
	 * Renderer::WriteDrawData writes a region of the draw-data buffer per frame in flight and returns each draw call its
	 * index in the whole buffer. Once the region is full it gives every further draw call the region's first index, so a
	 * full region's entries no longer tell the draw calls apart: those, and indices outside what was written, ask their
	 * entity instead.
	 *
	 * @param drawDataIndex The draw call's index in the draw-data buffer (WriteDrawData's return).
	 * @param regionStart The buffer index of this frame's region's first entry.
	 * @param written The entries WriteDrawData wrote to the region this frame.
	 * @param capacity The region's entries.
	 * @return The entry's index in the region, or std::nullopt when the draw call's entity must give its matrix.
	 */
	[[nodiscard]] inline std::optional<uint32_t> DrawDataEntry(const uint32_t drawDataIndex, const uint32_t regionStart,
		const uint32_t written, const uint32_t capacity)
	{
		if (written >= capacity || drawDataIndex < regionStart || drawDataIndex - regionStart >= written)
			return std::nullopt;
		return drawDataIndex - regionStart;
	}

}

// -------------------------------------------------------
