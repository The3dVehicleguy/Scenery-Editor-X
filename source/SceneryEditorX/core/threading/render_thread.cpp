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
#include <SceneryEditorX/renderer/renderer.h>

// -------------------------------------------------------

namespace SceneryEditorX
{

	/**
	 * @brief The render thread's id, read by IsCurrentThreadRT() on any thread while Run() and Terminate() change it:
	 * atomic, so no read races a write.
	 */
	static std::atomic<std::thread::id> s_RenderThreadID;

	// -------------------------------------------------------

	RenderThread::RenderThread(ThreadingPolicy policy)
		: m_ThreadingPolicy(policy), m_RenderThread("Render Thread")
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
		{
			// The render thread records its own id before its first frame, so it never asks IsCurrentThreadRT() before
			// the id is set
			m_RenderThread.Dispatch([this] {
				s_RenderThreadID = std::this_thread::get_id();
				Renderer::RenderThreadFunc(this);
			});
		}

		// The same id again, so the main thread sees it as soon as Run() returns (or an empty id when single-threaded)
		s_RenderThreadID = m_RenderThread.GetThreadID();
	}

	void RenderThread::Terminate()
	{
		// The last kick must find the render thread Idle: sent while a frame is still Busy, it would be overwritten when
		// that frame sets Idle, the render thread would wait for a kick that never comes, and Join() would never return
		BlockUntilRenderComplete();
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

		m_Handoff.Wait(waitForState);
	}

	void RenderThread::WaitAndSet(State waitForState, State setToState)
	{
		if (m_ThreadingPolicy == ThreadingPolicy::SingleThreaded)
			return;

		m_Handoff.WaitAndSet(waitForState, setToState);
	}

	void RenderThread::Set(State setToState)
	{
		if (m_ThreadingPolicy == ThreadingPolicy::SingleThreaded)
			return;

		m_Handoff.Set(setToState);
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
		const std::thread::id renderThreadID = s_RenderThreadID.load();
		SEDX_CORE_VERIFY(renderThreadID != std::thread::id());
		return renderThreadID == std::this_thread::get_id();
	}

	std::thread::id RenderThread::GetRenderThreadID()
	{
		return s_RenderThreadID.load();
	}

} // namespace SceneryEditorX

// -------------------------------------------------------

