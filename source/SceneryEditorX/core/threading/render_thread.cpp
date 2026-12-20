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
 * render_thread.cpp
 * -------------------------------------------------------
 * Created: 21/12/2025
 * -------------------------------------------------------
 */
#include "render_thread.h"
#include <condition_variable>
#include <mutex>
#include <SceneryEditorX/renderer/renderer.h>

// -------------------------------------------------------

namespace SceneryEditorX
{

	static std::thread::id s_RenderThreadID;

	// -------------------------------------------------------

	/**
	 * @brief The state the main thread and the render thread hand to each other, and the lock that orders the hand-offs.
	 *
	 * m_State only changes with m_Mutex held, and every change wakes the waiters on m_ConditionVariable. A waiter reads
	 * m_State with m_Mutex held, so each hand-off is a release of m_Mutex on one thread and an acquire on the other:
	 * whatever the main thread wrote before Kick() is visible to the render thread's frame, and whatever that frame wrote
	 * before it set State::Idle is visible to the main thread once BlockUntilRenderComplete() returns. The renderer's
	 * per-frame draw data relies on that ordering. The same standard primitives serve Windows, Linux and macOS.
	 */
	struct RenderThreadData
	{
		std::mutex m_Mutex;
		std::condition_variable m_ConditionVariable;
		RenderThread::State m_State = RenderThread::State::Idle;
	};

	// -------------------------------------------------------


	RenderThread::RenderThread(ThreadingPolicy policy)
		: m_Data(std::make_unique<RenderThreadData>()), m_ThreadingPolicy(policy), m_RenderThread("Render Thread")
	{
	}

	RenderThread::~RenderThread()
	{
		s_RenderThreadID = std::thread::id();
	}

	void RenderThread::Run()
	{
		m_IsRunning = true;
		if (m_ThreadingPolicy == ThreadingPolicy::MultiThreaded)
			m_RenderThread.Dispatch(Renderer::RenderThreadFunc, this);

		s_RenderThreadID = m_RenderThread.GetThreadID();
	}

	void RenderThread::Terminate()
	{
		m_IsRunning = false;
		Pump();

		if (m_ThreadingPolicy == ThreadingPolicy::MultiThreaded)
			m_RenderThread.Join();

		s_RenderThreadID = std::thread::id();
	}

	void RenderThread::Wait(State waitForState)
	{
		if (m_ThreadingPolicy == ThreadingPolicy::SingleThreaded)
			return;

		std::unique_lock lock(m_Data->m_Mutex);
		// The wait releases the mutex while it sleeps, so the other thread can change the state and wake this one
		m_Data->m_ConditionVariable.wait(lock, [this, waitForState] { return m_Data->m_State == waitForState; });
	}

	void RenderThread::WaitAndSet(State waitForState, State setToState)
	{
		if (m_ThreadingPolicy == ThreadingPolicy::SingleThreaded)
			return;

		std::unique_lock lock(m_Data->m_Mutex);
		m_Data->m_ConditionVariable.wait(lock, [this, waitForState] { return m_Data->m_State == waitForState; });
		m_Data->m_State = setToState;
		m_Data->m_ConditionVariable.notify_all();
	}

	void RenderThread::Set(State setToState)
	{
		if (m_ThreadingPolicy == ThreadingPolicy::SingleThreaded)
			return;

		std::lock_guard lock(m_Data->m_Mutex);
		m_Data->m_State = setToState;
		// Woken with the mutex held: a waiter that wakes takes the mutex, and sees the new state, once this returns
		m_Data->m_ConditionVariable.notify_all();
	}

	void RenderThread::Tick()
	{
		++m_AppThreadFrame;
	}

	void RenderThread::BlockUntilRenderComplete()
	{
		if (m_ThreadingPolicy == ThreadingPolicy::SingleThreaded)
			return;

		Wait(State::Idle);
	}

	void RenderThread::Kick()
	{
		if (m_ThreadingPolicy == ThreadingPolicy::MultiThreaded)
		{
			Set(State::Kick);
		}
		else
		{
			Renderer::WaitAndRender(this);
		}
	}

	void RenderThread::Pump()
	{
		Tick();
		Kick();
		BlockUntilRenderComplete();
	}

	bool RenderThread::IsCurrentThreadRT()
	{
		SEDX_CORE_VERIFY(s_RenderThreadID != std::thread::id());
		return s_RenderThreadID == std::this_thread::get_id();
	}

	std::thread::id RenderThread::GetRenderThreadID()
	{
		return s_RenderThreadID;
	}

} // namespace SceneryEditorX

// -------------------------------------------------------

