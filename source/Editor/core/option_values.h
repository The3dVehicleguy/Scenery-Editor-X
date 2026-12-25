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
 * option_values.h
 * -------------------------------------------------------
 * Created: 25/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <algorithm>
#include <charconv>
#include <concepts>
#include <cstddef>
#include <string_view>
#include <system_error>
#include <tuple>

// -------------------------------------------------------

namespace SceneryEditorX::OptionValues
{
	/**
	 * @brief Reads the whole numbers of a command line option's value, "30,30,7".
	 * @param numbers Set together, or not at all.
	 * @return False unless the text is exactly that many numbers that fit, with commas between them.
	 * @note Standard library only, and keep it so: ProjectFormatTests (OptionValuesTests.cpp) builds this header alone.
	 */
	template <std::integral... Numbers>
	[[nodiscard]] bool ReadNumbers(std::string_view text, Numbers &...numbers)
	{
		static_assert(sizeof...(Numbers) > 0);
		std::tuple<Numbers...> read{};
		size_t left = sizeof...(Numbers);
		const auto next = [&](auto &number)
		{
			text.remove_prefix(std::min(text.find_first_not_of(' '), text.size()));
			const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
			if (error != std::errc())
				return false;
			text.remove_prefix(static_cast<size_t>(end - text.data()));
			text.remove_prefix(std::min(text.find_first_not_of(' '), text.size()));
			if (--left == 0)
				return text.empty();
			if (!text.starts_with(','))
				return false;
			text.remove_prefix(1);
			return true;
		};
		if (!std::apply([&](auto &...number) { return (next(number) && ...); }, read))
			return false;
		std::tie(numbers...) = read;
		return true;
	}
}

// -------------------------------------------------------
