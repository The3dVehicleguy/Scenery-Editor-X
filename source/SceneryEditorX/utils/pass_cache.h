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
 * pass_cache.h
 * -------------------------------------------------------
 * Created: 14/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace SceneryEditorX::Utils
{
	/**
	 * @class PassCache
	 * @brief Values kept by a small integer key (such as an entity's index) for one pass, all forgotten when the next
	 * pass begins.
	 *
	 * Begin() doesn't touch the slots: each slot carries the number of the pass that wrote it, and only the current
	 * pass's slots are found. When the pass number wraps, the slots are cleared once, so a slot written a full cycle
	 * earlier can't match again. WorldMatrixCache keeps the renderer's draw-list and light walks' world matrices in one.
	 *
	 * @tparam Value The kept value.
	 * @tparam Pass The pass counter: unsigned, at most 32 bits (a slot keeps it in its upper half). Tests use a narrow
	 * one to reach the wrap.
	 */
	template <typename Value, std::unsigned_integral Pass = uint32_t>
	class PassCache
	{
		static_assert(sizeof(Pass) <= sizeof(uint32_t), "a slot keeps the pass number in its upper 32 bits");

	public:
		/** @brief Starts a pass: the values the last pass kept are forgotten. */
		void Begin()
		{
			m_Values.clear();
			if (++m_Pass == 0)
			{
				// The pass number wrapped: no slot an earlier pass wrote may match the new one
				std::ranges::fill(m_Slots, 0);
				m_Pass = 1;
			}
		}

		/**
		 * @brief The value this pass stored for a key.
		 * @param key The key.
		 * @return The value, or nullptr when this pass hasn't stored one. Valid until the next Store() or Begin().
		 */
		[[nodiscard]] const Value *Find(const size_t key) const
		{
			if (key >= m_Slots.size() || (m_Slots[key] >> 32) != m_Pass)
				return nullptr;
			return &m_Values[static_cast<uint32_t>(m_Slots[key])];
		}

		/**
		 * @brief Keeps a key's value for the rest of the pass; storing the key again replaces it.
		 * @param key The key.
		 * @param value The value.
		 */
		void Store(const size_t key, const Value &value)
		{
			if (key >= m_Slots.size())
			{
				m_Slots.resize(std::max(key + 1, m_Slots.size() + m_Slots.size() / 2), 0);
			}
			else if ((m_Slots[key] >> 32) == m_Pass)
			{
				// Stored before in this pass: the new value takes the old one's place
				m_Values[static_cast<uint32_t>(m_Slots[key])] = value;
				return;
			}
			m_Slots[key] = (static_cast<uint64_t>(m_Pass) << 32) | static_cast<uint64_t>(m_Values.size());
			m_Values.push_back(value);
		}

	private:
		std::vector<uint64_t> m_Slots;	// By key: (pass << 32) | the value's index in m_Values
		std::vector<Value> m_Values;	// This pass's values
		Pass m_Pass = 1;				// Never 0, so a zeroed slot matches no pass
	};
}
