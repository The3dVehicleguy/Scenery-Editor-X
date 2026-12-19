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
 * xp_dds_format.h
 * -------------------------------------------------------
 * Created: 19/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <algorithm>
#include <bit>
#include <cstdint>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * @class DdsChannelMask
	 * @brief One channel of an uncompressed DDS pixel, read through the header's bit mask for it and scaled to 0 - 255.
	 * Shared by the texture loader and the thumbnail reader. Any mask is safe, since a damaged or hand-made file can
	 * hold any: a mask of all 32 bits, a field wider than 24 bits, or one with holes (its bits are read as one number
	 * from its lowest set bit, so a holed mask still reads 0 - 255 in the order of its bits). Standard library only.
	 */
	class DdsChannelMask
	{
	public:
		/** @brief A channel without a mask: it reads the fallback. */
		constexpr DdsChannelMask() = default;

		/**
		 * @brief A channel read through a mask.
		 * @param mask The channel's bits in the pixel (0: the file has no such channel).
		 */
		constexpr explicit DdsChannelMask(const uint32_t mask) : m_Mask(mask)
		{
			if (m_Mask != 0)
			{
				m_Shift = static_cast<uint32_t>(std::countr_zero(m_Mask));
				m_Max = m_Mask >> m_Shift;
			}
		}

		/**
		 * @brief Whether the channel has no mask.
		 * @return True when Read() gives the fallback.
		 */
		[[nodiscard]] constexpr bool IsEmpty() const { return m_Mask == 0; }

		/**
		 * @brief Reads the channel from a pixel, rounded to the nearest 8-bit value.
		 * @param pixel The pixel's bytes, little endian (a 24-bit pixel has its top byte 0).
		 * @param fallback What a channel without a mask reads (0 for color, 255 for alpha).
		 * @return 0 - 255: 0 when none of the mask's bits are set, 255 when all are.
		 */
		[[nodiscard]] constexpr uint8_t Read(const uint32_t pixel, const uint8_t fallback) const
		{
			if (m_Max == 0)
				return fallback;
			// 64-bit: a field wider than 24 bits times 255 overflows 32 bits. value <= m_Max, so the result is <= 255.
			const uint64_t value = (pixel & m_Mask) >> m_Shift;
			return static_cast<uint8_t>((value * 255u + m_Max / 2) / m_Max);
		}

	private:
		uint32_t m_Mask = 0;	// The channel's bits in the pixel
		uint32_t m_Shift = 0;	// Lowest set bit of the mask
		uint32_t m_Max = 0;		// The mask moved down to bit 0: what a pixel with all its bits set reads as (0: no mask)
	};

	// -------------------------------------------------------

	/**
	 * @brief The number of levels in a full mip chain: the top level, then halved (rounded down, at least 1) down to 1 x 1.
	 * @param width The top level's width.
	 * @param height The top level's height.
	 * @return floor(log2(max(width, height))) + 1, at most 32; 1 for a size of 0.
	 */
	[[nodiscard]] constexpr uint32_t GetDdsMipLimit(const uint32_t width, const uint32_t height)
	{
		return std::max(1u, static_cast<uint32_t>(std::bit_width(std::max(width, height))));
	}

	/**
	 * @brief The mip levels to read from a DDS file: the header's count, at least 1 and at most the full chain, so no
	 * level's size is shifted right by 32 bits or more and Vulkan's mip limit holds.
	 * @param headerMips dwMipMapCount from the header (1 when DDSD_MIPMAPCOUNT is not set).
	 * @param width The top level's width.
	 * @param height The top level's height.
	 * @return 1 - GetDdsMipLimit(width, height).
	 */
	[[nodiscard]] constexpr uint32_t ClampDdsMipCount(const uint32_t headerMips, const uint32_t width, const uint32_t height)
	{
		return std::clamp(headerMips, 1u, GetDdsMipLimit(width, height));
	}
}
