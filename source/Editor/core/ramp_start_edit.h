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
 * ramp_start_edit.h
 * -------------------------------------------------------
 * Created: 25/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <cmath>
#include <limits>
#include <optional>
#include <SceneryEditorX/xplane/xp_apt.h>
#include <utility>

// -------------------------------------------------------

namespace SceneryEditorX
{
	/**
	 * @class RampStartEdit
	 * @brief Knows what a ramp start was before one of its fields was edited, for undo. Text fields write to it with every
	 * key, and say that they are done when they are left.
	 *
	 * Begin() goes before the fields and End() after them, in every frame they show.
	 * @note Standard library only, and keep it so: ProjectFormatTests (RampStartEditTests.cpp) builds this header without ImGui.
	 */
	class RampStartEdit
	{
	public:
		/** @brief One that isn't what the fields left behind is another one, or was changed elsewhere: it is edited from there. */
		void Begin(const XPlane::AptStartup &startup)
		{
			if (!m_Left || !IsSame(*m_Left, startup))
				m_Before = startup;
		}

		/**
		 * @param done True when a field is done with an edit, or none is active any more.
		 * @return What the ramp start was before that edit; nothing when it isn't done, or changed nothing.
		 */
		[[nodiscard]] std::optional<XPlane::AptStartup> End(const XPlane::AptStartup &startup, const bool done)
		{
			m_Left = startup;
			if (!done || (m_Before && IsSame(*m_Before, startup)))
				return std::nullopt;
			return std::exchange(m_Before, startup);
		}

	private:
		/** @brief With a NaN, which a file may hold and == finds equal to nothing, the same as one. */
		static bool IsSame(XPlane::AptStartup a, XPlane::AptStartup b)
		{
			for (XPlane::AptStartup *startup : { &a, &b })
			{
				const auto replace = [](auto &value) { if (std::isnan(value)) value = std::numeric_limits<float>::infinity(); };
				replace(startup->latitude);
				replace(startup->longitude);
				replace(startup->heading);
			}
			return a == b;
		}

		std::optional<XPlane::AptStartup> m_Before;
		std::optional<XPlane::AptStartup> m_Left;		// By the fields, a frame ago
	};
}

// -------------------------------------------------------
