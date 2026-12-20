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
 * render_data.h
 * -------------------------------------------------------
 * Created: 11/02/2026
 * -------------------------------------------------------
 */
#pragma once
#include "vulkan_support.h"
#include <SceneryEditorX/renderer/attachment_load.h>
#include <array>
#include <colors.h>
#include <limits>
#include <string>
#include <vma/vk_mem_alloc.h>

// -----------------------------------------------------------------

namespace SceneryEditorX
{

	/* Constant representing an invalid Vulkan index. */
	#define INVALID_VK_INDEX 0xFFFFFFFF

	/* Vulkan API version supported by the m_Device */
	struct ApiVersion
	{
		uint32_t variant = 0, major = 0, minor = 0, patch = 0; // Vulkan version is encoded as: variant(2 bits), major(10 bits), minor(10 bits), patch(10 bits)

		/**
		 * @brief Returns the Vulkan version as a string.
		 * @return A string representing the Vulkan version in the format "major.minor.patch".
		 */
		[[nodiscard]] std::string VulkanVersionStr() const
		{
			return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
		}
	};

#pragma region Renderer Limits

	constexpr uint8_t  MAX_CONSTANT_BUFFER_COUNT		= 8;
	constexpr uint32_t MAX_ARRAY_SIZE					= 16384;

	/**
	 * Slots in the bindless material texture array. Every material takes 36 slots (9 texture types x 4,
	 * Renderer::MATERIAL_SLOT_STRIDE), so this holds 1820 distinct materials (Renderer::MAX_MATERIALS, the entries of the
	 * material parameter buffer, which is indexed by index / MATERIAL_SLOT_STRIDE): enough for an airport
	 * with hundreds of different X-Plane objects. Kept apart from MAX_ARRAY_SIZE, which also sizes the storage image pools.
	 */
	constexpr uint32_t MAX_MATERIAL_TEXTURES			= 65536;

	constexpr uint32_t MIP_LIST							= std::numeric_limits<uint32_t>::max();
	constexpr uint32_t ALL_MIPS							= std::numeric_limits<uint32_t>::max();

	// RHI_DEPTH_LOAD, DEPTH_LOAD and DEPTH_DONT_CARE, the color sentinels' components and what a pass does with each
	// clear value are in attachment_load.h, which the unit tests can build without Vulkan.
	const Color COLOR_DONT_CARE							= Color(COLOR_DONT_CARE_RED, 0.0f, 0.0f, 0.0f);
	const Color COLOR_LOAD								= Color(COLOR_LOAD_RED, 0.0f, 0.0f, 0.0f);

	inline constexpr uint32_t STENCIL_DONT_CARE			= std::numeric_limits<uint32_t>::max();
	/**
	 * @brief The default PipelineState::clearStencil: no stencil value of the pipeline's own. The stencil is loaded or
	 * cleared with the depth (CommandList::BeginRenderPass), and a clear writes PipelineState::clearStencil, so this
	 * must stay 0.
	 */
	inline constexpr uint32_t STENCIL_LOAD				= 0;

	/** Maximum simultaneous colour render targets in a PipelineState. */
	inline constexpr uint32_t MAX_RENDER_TARGET_COUNT	= 8;
	/**
	 * Colour targets the g-buffer writes (Renderer::Pass_GBuffer, gbuffer.slang SV_Target0 - 7, the last the drape order of
	 * issue #122). Vulkan guarantees only 4 colour attachments; a GPU with fewer than this is not picked (device.cpp).
	 */
	inline constexpr uint32_t GBUFFER_COLOR_TARGET_COUNT = 8;
	static_assert(GBUFFER_COLOR_TARGET_COUNT <= MAX_RENDER_TARGET_COUNT, "The g-buffer's colour targets must fit in a pipeline state");
	static_assert(GBUFFER_COLOR_TARGET_COUNT == VULKAN_REQUIRED_COLOR_ATTACHMENTS, "The startup check (vulkan_support.h) must ask for the g-buffer's colour targets");
	inline constexpr uint32_t MAX_SHADER_STAGES			= 8;
	inline constexpr uint32_t RENDERER_MAX_DRAW_CALLS	= 16384;	// An airport with its scenery objects runs to ~10k draws
	inline constexpr uint32_t RENDERER_MAX_WATER_DRAW_CALLS = 256;	// Water bodies (one per terrain tile and kind): Pass_Water
	inline constexpr uint32_t MAX_MIP_COUNT				= 16;
	inline constexpr uint32_t MAX_DESCRIPTOR_SET_COUNT	= 512;
	static constexpr uint32_t MAX_FRAMES_IN_FLIGHT		= 2;
	static constexpr uint32_t MAX_BUFFER_UPDATE_SIZE	= 65536; // vkCmdUpdateBuffer has a limit of 65536 bytes
	static constexpr uint32_t MAX_DRAW_CALLS			= 20000; // Maximum number of draw calls per frame; used to size CPU-side staging arrays for draw data, etc.
	static constexpr uint32_t MAX_INSTANCE_COUNT		= 1024;  // Maximum number of instances per draw call; used to size instance data buffers and limit draw calls to avoid GPU timeouts
	static constexpr uint32_t MAX_RESOURCE_LIFETIME		= 100;	 // Maximum number of frames a resource can live; used to manage resource lifetimes and avoid GPU timeouts
	static constexpr uint32_t DRAW_DATA_BUFFER_COUNT	= 4;	 // Matches the command list pool size to avoid cpu-gpu memcpy races
	static constexpr uint32_t LIGHT_TABLE_REGIONS		= DRAW_DATA_BUFFER_COUNT; // Light tables of MAX_ARRAY_SIZE lights the CPU writes in turn (Renderer::UpdateLights)
	// The table being written must not be one a frame still on the GPU reads: one region per frame in flight, plus the new one
	static_assert(LIGHT_TABLE_REGIONS >= MAX_FRAMES_IN_FLIGHT + 1, "the light buffer needs a region per frame in flight plus one");

#pragma endregion

#pragma region Shader Data

	struct ShaderData
	{
		std::array<float, 16> viewProjection{};
	};

	struct ShaderDataBuffer
	{
		VkBuffer buffer = VK_NULL_HANDLE;
		VmaAllocation allocation = VK_NULL_HANDLE;
		void *mapped = nullptr;
		VkDeviceAddress deviceAddress = 0;
	};

#pragma endregion

}

// -----------------------------------------------------------------
