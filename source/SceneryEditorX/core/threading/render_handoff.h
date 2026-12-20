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
 * render_handoff.h
 * -------------------------------------------------------
 * Created: 19/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <condition_variable>
#include <cstdint>
#include <mutex>

// -------------------------------------------------------

namespace SceneryEditorX
{

	/**
	 * @brief The frame hand-off between the main thread and the render thread: a state and the lock that orders it.
	 *
	 * RenderThread keeps one of these. The state only changes with the mutex held, and every change wakes every waiter.
	 * A waiter reads the state with the mutex held, so each hand-off is a release of the mutex on one thread and an
	 * acquire on the other: whatever the main thread wrote before it set State::Kick is visible to the render thread's
	 * frame, and whatever that frame wrote before it set State::Idle is visible to the main thread once its wait for
	 * State::Idle returns. The renderer's per-frame draw data relies on that ordering.
	 *
	 * Standard library only, the same on Windows, Linux and macOS, so the unit suites test it without the renderer
	 * (source/Tests/environment_tests/RenderThreadTests.cpp).
	 */
	class RenderHandoff
	{
	public:
		/**
		 * @brief Where the hand-off stands.
		 *
		 * Idle: no frame in flight, the main thread may build the next one. Kick: the main thread has handed a frame
		 * over and the render thread has not taken it yet. Busy: the render thread is rendering it, and sets Idle when
		 * it is done.
		 */
		enum class State : uint8_t
		{
			Idle = 0,
			Busy,
			Kick
		};

		/**
		 * @brief Blocks until the state is waitForState. Returns at once if it already is.
		 * @param waitForState The state to wait for.
		 */
		void Wait(const State waitForState)
		{
			std::unique_lock lock(m_Mutex);
			// The wait releases the mutex while it sleeps, so the other thread can change the state and wake this one
			m_ConditionVariable.wait(lock, [this, waitForState] { return m_State == waitForState; });
		}

		/**
		 * @brief Blocks until the state is waitForState, then sets it to setToState and wakes every waiter, all under
		 * one lock, so no other thread sees waitForState in between.
		 * @param waitForState The state to wait for.
		 * @param setToState The state to set once it is reached.
		 */
		void WaitAndSet(const State waitForState, const State setToState)
		{
			std::unique_lock lock(m_Mutex);
			m_ConditionVariable.wait(lock, [this, waitForState] { return m_State == waitForState; });
			m_State = setToState;
			m_ConditionVariable.notify_all();
		}

		/**
		 * @brief Sets the state and wakes every waiter.
		 * @param setToState The new state.
		 */
		void Set(const State setToState)
		{
			std::lock_guard lock(m_Mutex);
			m_State = setToState;
			// Woken with the mutex held: a waiter that wakes takes the mutex, and sees the new state, once this returns
			m_ConditionVariable.notify_all();
		}

		/**
		 * @brief The state now. Another thread may change it as soon as this returns.
		 * @return The current state.
		 */
		[[nodiscard]] State GetState() const
		{
			std::lock_guard lock(m_Mutex);
			return m_State;
		}

	private:
		mutable std::mutex m_Mutex;
		std::condition_variable m_ConditionVariable;
		State m_State = State::Idle;
	};

}

// -------------------------------------------------------
