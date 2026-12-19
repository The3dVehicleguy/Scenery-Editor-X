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
 * DdsFormatTests.cpp
 * -------------------------------------------------------
 * Created: 19/12/2026
 * -------------------------------------------------------
 */
#include <catch2/catch_all.hpp>
#include <SceneryEditorX/xplane/xp_dds_format.h>
#include <algorithm>
#include <array>
#include <cstdint>

// -------------------------------------------------------

using namespace SceneryEditorX::XPlane;

namespace
{
	/**
	 * @brief A mask of `bits` contiguous set bits starting at bit `shift`.
	 * @param shift Lowest bit of the field.
	 * @param bits Width of the field, 1 - 32, with shift + bits <= 32.
	 * @return The mask.
	 */
	uint32_t ContiguousMask(const uint32_t shift, const uint32_t bits)
	{
		const uint64_t field = (uint64_t{ 1 } << bits) - 1u;
		return static_cast<uint32_t>(field << shift);
	}

	/**
	 * @brief A channel read as a number, so a failed check prints 255 rather than a character.
	 * @param channel The channel.
	 * @param pixel The pixel it reads.
	 * @param fallback What a channel without a mask reads.
	 * @return The 8-bit value.
	 */
	int Level(const DdsChannelMask &channel, const uint32_t pixel, const uint8_t fallback = 0)
	{
		return channel.Read(pixel, fallback);
	}
}

// -------------------------------------------------------

TEST_CASE("DDS channel masks read 8-bit channels unchanged", "[dds][mask]")
{
	const uint32_t pixel = 0x11223344u;
	CHECK(Level(DdsChannelMask(0x00FF0000u), pixel) == 0x22);
	CHECK(Level(DdsChannelMask(0x0000FF00u), pixel) == 0x33);
	CHECK(Level(DdsChannelMask(0x000000FFu), pixel) == 0x44);
	CHECK(Level(DdsChannelMask(0xFF000000u), pixel) == 0x11);

	const DdsChannelMask green(0x0000FF00u);
	uint32_t mismatches = 0;
	for (uint32_t value = 0; value < 256; ++value)
		mismatches += green.Read((value << 8) | 0xFF0000FFu, 0) != value ? 1u : 0u;
	CHECK(mismatches == 0);
}

TEST_CASE("DDS channel masks scale narrow channels to the full range", "[dds][mask]")
{
	// Rounded to the nearest 8-bit value: 16 / 31 x 255 = 131.6
	const DdsChannelMask five(0x0000001Fu);
	CHECK(Level(five, 31, 0) == 255);
	CHECK(Level(five, 16, 0) == 132);
	CHECK(Level(five, 0, 0) == 0);

	const DdsChannelMask one(0x00000080u);
	CHECK(Level(one, 0x80, 0) == 255);
	CHECK(Level(one, 0x7F, 0) == 0);
}

TEST_CASE("A DDS channel mask of all 32 bits reads without dividing by zero", "[dds][mask]")
{
	const DdsChannelMask all(0xFFFFFFFFu);
	CHECK_FALSE(all.IsEmpty());
	CHECK(Level(all, 0xFFFFFFFFu, 0) == 255);
	CHECK(Level(all, 0x80000000u, 0) == 128);
	CHECK(Level(all, 0x7FFFFFFFu, 0) == 127);
	CHECK(Level(all, 0u, 7) == 0);
}

TEST_CASE("DDS channel masks of 25 to 31 bits keep their full range", "[dds][mask]")
{
	for (uint32_t bits = 25; bits <= 31; ++bits)
	{
		for (const uint32_t shift : { 0u, 32u - bits })
		{
			CAPTURE(bits, shift);
			const uint32_t mask = ContiguousMask(shift, bits);
			const DdsChannelMask channel(mask);
			CHECK(Level(channel, mask, 0) == 255);
			CHECK(Level(channel, 0u, 9) == 0);
			CHECK(Level(channel, ~mask, 0) == 0);
			CHECK(Level(channel, 1u << (shift + bits - 1), 0) == 128);	// The field's top bit alone
		}
	}
}

TEST_CASE("Every contiguous DDS channel mask reads 0 - 255 in order", "[dds][mask]")
{
	for (uint32_t bits = 1; bits <= 32; ++bits)
	{
		for (uint32_t shift = 0; shift + bits <= 32; ++shift)
		{
			CAPTURE(bits, shift);
			const uint32_t mask = ContiguousMask(shift, bits);
			const DdsChannelMask channel(mask);
			REQUIRE(Level(channel, mask, 0) == 255);
			REQUIRE(Level(channel, 0u, 0) == 0);
			REQUIRE(Level(channel, ~mask, 0) == 0);
			if (bits >= 8)
				REQUIRE(Level(channel, 1u << (shift + bits - 1), 0) == 128);

			// Field values 0, 1, a third, half, all but one and all, smallest first, read in order
			const uint64_t max = mask >> shift;
			std::array<uint64_t, 6> values = { 0, 1, max / 3, max / 2, max - 1, max };
			std::sort(values.begin(), values.end());
			uint32_t previous = 0;
			for (const uint64_t value : values)
			{
				const uint32_t read = channel.Read(static_cast<uint32_t>((value & max) << shift), 0);
				REQUIRE(read >= previous);
				previous = read;
			}
		}
	}
}

TEST_CASE("DDS channel masks with holes read 0 - 255 in the order of their bits", "[dds][mask]")
{
	for (const uint32_t mask : { 0x00FF00FFu, 0x80000001u, 0xAAAAAAAAu, 0xF0F0F0F0u, 0xFFFF0001u, 0x0000F00Fu })
	{
		CAPTURE(mask);
		const DdsChannelMask channel(mask);
		CHECK(Level(channel, mask, 0) == 255);
		CHECK(Level(channel, 0u, 0) == 0);
		CHECK(Level(channel, ~mask, 0) == 0);

		// Each of the mask's bits alone, low to high, never reads below the one before, nor does their running sum
		uint32_t previousSingle = 0, previousSum = 0, sum = 0;
		for (uint32_t bit = 0; bit < 32; ++bit)
		{
			if ((mask & (1u << bit)) == 0)
				continue;
			CAPTURE(bit);
			const uint32_t single = channel.Read(1u << bit, 0);
			CHECK(single >= previousSingle);
			previousSingle = single;

			sum |= 1u << bit;
			const uint32_t summed = channel.Read(sum, 0);
			CHECK(summed >= previousSum);
			previousSum = summed;
		}
		CHECK(previousSum == 255);
	}
}

TEST_CASE("A DDS channel mask of 0 reads the fallback", "[dds][mask]")
{
	const DdsChannelMask none(0u);
	CHECK(none.IsEmpty());
	CHECK(Level(none, 0xFFFFFFFFu, 0) == 0);
	CHECK(Level(none, 0xFFFFFFFFu, 255) == 255);
	CHECK(DdsChannelMask{}.IsEmpty());
	CHECK(Level(DdsChannelMask{}, 0x12345678u, 77) == 77);
}

TEST_CASE("A DDS header's mip count is clamped to the image's mip chain", "[dds][mips]")
{
	CHECK(GetDdsMipLimit(1, 1) == 1);
	CHECK(GetDdsMipLimit(2, 1) == 2);
	CHECK(GetDdsMipLimit(1, 2) == 2);
	CHECK(GetDdsMipLimit(256, 64) == 9);
	CHECK(GetDdsMipLimit(300, 200) == 9);		// 300 150 75 37 18 9 4 2 1
	CHECK(GetDdsMipLimit(16384, 16384) == 15);
	CHECK(GetDdsMipLimit(0xFFFFFFFFu, 1) == 32);
	CHECK(GetDdsMipLimit(0, 0) == 1);

	CHECK(ClampDdsMipCount(0, 256, 256) == 1);
	CHECK(ClampDdsMipCount(1, 256, 256) == 1);
	CHECK(ClampDdsMipCount(4, 256, 256) == 4);
	CHECK(ClampDdsMipCount(9, 256, 256) == 9);
	CHECK(ClampDdsMipCount(10, 256, 256) == 9);
	CHECK(ClampDdsMipCount(40, 1, 1) == 1);
	CHECK(ClampDdsMipCount(0xFFFFFFFFu, 16384, 16384) == 15);

	// Every level of a clamped chain is a size shifted right by less than 32 bits
	for (const uint32_t size : { 1u, 3u, 4096u, 16384u, 0xFFFFFFFFu })
	{
		CAPTURE(size);
		CHECK(ClampDdsMipCount(0xFFFFFFFFu, size, size) <= 32);
		CHECK(ClampDdsMipCount(0xFFFFFFFFu, size, 1) <= 32);
	}
}
