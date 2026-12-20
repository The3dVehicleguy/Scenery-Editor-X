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
#include "render_handoff.h"
#include "thread.h"
#include <atomic>
#include <cstdint>
#include <thread>

// -------------------------------------------------------

namespace SceneryEditorX
{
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
		 * @brief Where the frame hand-off between the main thread and the render thread stands: Idle, Kick (handed over
		 * by Kick(), not taken yet) or Busy (being rendered). See RenderHandoff::State.
		 */
		using State = RenderHandoff::State;

		RenderThread(ThreadingPolicy policy);
		~RenderThread();

		void Run();

		/** @brief Whether the render thread keeps taking frames. Terminate() clears it before it kicks the last one. */
		bool IsRunning() const { return m_IsRunning; }

		/**
		 * @brief Stops the render thread: waits for the frame in flight, clears the running flag, kicks one last frame,
		 * waits for it and joins the thread. Call it once, after Run().
		 */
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

		/**
		 * @brief Hands the next frame to the render thread (sets Kick), or renders it at once under
		 * ThreadingPolicy::SingleThreaded.
		 * @note Call it only while the render thread is Idle, after BlockUntilRenderComplete(): a kick set while a frame
		 * is still Busy is overwritten when that frame sets Idle, and is lost.
		 */
		void Kick();

		/** @brief One frame in lockstep: Tick(), Kick(), then BlockUntilRenderComplete(). Kick()'s note applies. */
		void Pump();
		static bool IsCurrentThreadRT();

		/**
		 * @brief The render thread's id, recorded by the render thread itself before its first frame and by Run() before
		 * it returns; safe to read on any thread.
		 * @return The id, or an empty std::thread::id when no render thread runs (ThreadingPolicy::SingleThreaded, or
		 * before Run() and after Terminate()).
		 */
		static std::thread::id GetRenderThreadID();

	private:
		RenderHandoff m_Handoff;
		ThreadingPolicy m_ThreadingPolicy;
		Thread m_RenderThread;

		/**
		 * @brief Read by the render thread each time it takes a kick; Terminate() clears it on the main thread before it
		 * sends the last kick.
		 */
		std::atomic<bool> m_IsRunning = false;
		std::atomic<uint32_t> m_AppThreadFrame = 0;
	};


}

// -------------------------------------------------------
