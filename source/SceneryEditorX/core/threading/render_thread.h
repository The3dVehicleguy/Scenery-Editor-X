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
 * render_thread.h
 * -------------------------------------------------------
 * Created: 14/7/2025
 * -------------------------------------------------------
 */
#pragma once
#include "thread.h"
#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>

// -------------------------------------------------------

namespace SceneryEditorX
{
	struct RenderThreadData;

	enum class ThreadingPolicy : uint8_t
	{
		None = 0,
		SingleThreaded,
		MultiThreaded // MultiThreaded will create a Render Thread
	};

	class RenderThread
	{
	public:
		/**
		 * @brief Where the frame hand-off between the main thread and the render thread stands.
		 *
		 * Idle: no frame in flight, the main thread may build the next one. Kick: the main thread has handed a frame
		 * over (Kick()) and the render thread has not taken it yet. Busy: the render thread is rendering it, and sets
		 * Idle when it is done.
		 */
		enum class State : uint8_t
		{
			Idle = 0,
			Busy,
			Kick
		};

		RenderThread(ThreadingPolicy policy);
		~RenderThread();

		void Run();

		/** @brief Whether the render thread keeps taking frames. Terminate() clears it before it kicks the last one. */
		bool IsRunning() const { return m_IsRunning; }
		void Terminate();

		/**
		 * @brief Blocks until the hand-off state is waitForState. Returns at once under ThreadingPolicy::SingleThreaded.
		 * @param waitForState The state to wait for.
		 */
		void Wait(State waitForState);

		/**
		 * @brief Blocks until the hand-off state is waitForState, then sets it to setToState and wakes every waiter, all
		 * under one lock. Returns at once under ThreadingPolicy::SingleThreaded.
		 * @param waitForState The state to wait for.
		 * @param setToState The state to set once it is reached.
		 */
		void WaitAndSet(State waitForState, State setToState);

		/**
		 * @brief Sets the hand-off state and wakes every waiter. Does nothing under ThreadingPolicy::SingleThreaded.
		 * @param setToState The new state.
		 */
		void Set(State setToState);

		void Tick();
		void BlockUntilRenderComplete();
		void Kick();
		void Pump();
		static bool IsCurrentThreadRT();

		/**
		 * @brief The render thread's id, recorded by Run() before the first frame is kicked.
		 * @return The id, or an empty std::thread::id when no render thread runs (ThreadingPolicy::SingleThreaded, or
		 * before Run() and after Terminate()).
		 */
		static std::thread::id GetRenderThreadID();

	private:
		std::unique_ptr<RenderThreadData> m_Data;
		ThreadingPolicy m_ThreadingPolicy;
		Thread m_RenderThread;

		/** @brief Read by the render thread between frames while Terminate() may clear it on the main thread. */
		std::atomic<bool> m_IsRunning = false;
		std::atomic<uint32_t> m_AppThreadFrame = 0;
	};


}

// -------------------------------------------------------
