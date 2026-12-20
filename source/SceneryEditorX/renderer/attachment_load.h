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
 * attachment_load.h
 * -------------------------------------------------------
 * Created: 19/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <cstdint>
#include <limits>

// -------------------------------------------------------

namespace SceneryEditorX
{
	/** @brief Clear depth (PipelineState::clearDepth) that keeps the depth a pass starts with instead of clearing it. */
	inline constexpr float RHI_DEPTH_LOAD				= -1.0f;
	/** @brief Another name for RHI_DEPTH_LOAD. */
	inline constexpr float DEPTH_LOAD					= RHI_DEPTH_LOAD;
	/** @brief Clear depth that lets a pass discard the depth it starts with. */
	inline constexpr float DEPTH_DONT_CARE				= std::numeric_limits<float>::max();

	/** @brief Alpha of RHI_COLOR_LOAD, the clear color (0, 0, 0, -1) that keeps a color target instead of clearing it. */
	inline constexpr float COLOR_LOAD_ALPHA				= -1.0f;
	/** @brief Red of COLOR_LOAD (+infinity, 0, 0, 0), an older spelling of RHI_COLOR_LOAD that still loads. */
	inline constexpr float COLOR_LOAD_RED				= std::numeric_limits<float>::infinity();
	/** @brief Red of COLOR_DONT_CARE (the largest float, 0, 0, 0), which lets a pass discard a color target. */
	inline constexpr float COLOR_DONT_CARE_RED			= std::numeric_limits<float>::max();

	/**
	 * @brief What a render pass does with an attachment's contents when it begins: keeps them (Load), may discard them
	 * (DontCare) or clears them to the pipeline state's value (Clear).
	 */
	enum class AttachmentLoad : uint8_t
	{
		Load,
		DontCare,
		Clear
	};

	/**
	 * @brief What a render pass does with a color target, from the pipeline state's clear color for it.
	 * @param r Red of the clear color.
	 * @param g Green of the clear color.
	 * @param b Blue of the clear color.
	 * @param a Alpha of the clear color.
	 * @return Load for RHI_COLOR_LOAD (0, 0, 0, -1) and the older COLOR_LOAD, DontCare for COLOR_DONT_CARE, Clear for any
	 * other color.
	 * @note Exact matches only, each component compared with == as xMath::Color's == compares them: -0 counts as 0, a NaN
	 * matches nothing, and a color that is only close to a sentinel (a negative alpha, say) is a color to clear to.
	 * CommandList::BeginRenderPass and PipelineState::HasClearValues both read clear colors through this (the
	 * PipelineStateColor overload), so a pipeline that would clear a target never continues another pipeline's pass.
	 */
	[[nodiscard]] constexpr AttachmentLoad GetColorAttachmentLoad(const float r, const float g, const float b, const float a) noexcept
	{
		if (r == COLOR_DONT_CARE_RED && g == 0.0f && b == 0.0f && a == 0.0f)
			return AttachmentLoad::DontCare;
		if (r == 0.0f && g == 0.0f && b == 0.0f && a == COLOR_LOAD_ALPHA)
			return AttachmentLoad::Load;
		if (r == COLOR_LOAD_RED && g == 0.0f && b == 0.0f && a == 0.0f)
			return AttachmentLoad::Load;
		return AttachmentLoad::Clear;
	}

	/**
	 * @brief What a render pass does with the depth target (and the stencil, loaded or cleared with it).
	 * @param depth PipelineState::clearDepth.
	 * @return Load for DEPTH_LOAD (RHI_DEPTH_LOAD), DontCare for DEPTH_DONT_CARE, Clear for any other depth (0 is the far
	 * plane of SEDX's reverse-Z depth).
	 * @note Exact matches only, as for colors. Read by CommandList::BeginRenderPass and PipelineState::HasClearValues alike.
	 */
	[[nodiscard]] constexpr AttachmentLoad GetDepthAttachmentLoad(const float depth) noexcept
	{
		if (depth == DEPTH_DONT_CARE)
			return AttachmentLoad::DontCare;
		if (depth == DEPTH_LOAD)
			return AttachmentLoad::Load;
		return AttachmentLoad::Clear;
	}

}

// -------------------------------------------------------
