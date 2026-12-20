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
 * thread.cpp
 * -------------------------------------------------------
 * Created: 22/6/2025
 * -------------------------------------------------------
 */
#include "thread.h"

#if defined(_WIN32)
	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include <windows.h>
#elif defined(__linux__) || defined(__APPLE__)
	#include <pthread.h>
#endif

// -------------------------------------------------------

namespace SceneryEditorX
{
#if defined(__linux__) || defined(__APPLE__)
	namespace
	{
		/**
		 * @brief A thread name cut to the bytes the platform keeps, back to where a UTF-8 character starts so that no
		 * character is split.
		 * @param name The name, in UTF-8.
		 * @param maxBytes The longest name the platform takes, not counting its terminating zero.
		 * @return The whole name if it fits, else its first bytes up to maxBytes, ending on a whole character.
		 */
		std::string CutThreadName(const std::string &name, const size_t maxBytes)
		{
			size_t length = name.size() < maxBytes ? name.size() : maxBytes;
			while (length > 0 && length < name.size() && (static_cast<unsigned char>(name[length]) & 0xC0) == 0x80)
				--length;
			return name.substr(0, length);
		}
	}
#endif

	Thread::Thread(const std::string &name) : m_Name(name) {}

	void Thread::SetName(const std::string &name)
	{
		m_Name = name;
	}

	void Thread::NameCurrentThread(const std::string &name)
	{
#if defined(_WIN32)
		// The name is UTF-8, as on Linux and macOS; bytes that aren't valid UTF-8 become U+FFFD
		std::wstring wideName;
		const int nameBytes = static_cast<int>(name.size());
		const int wideLength = MultiByteToWideChar(CP_UTF8, 0, name.data(), nameBytes, nullptr, 0);
		if (wideLength > 0)
		{
			wideName.resize(static_cast<size_t>(wideLength));
			MultiByteToWideChar(CP_UTF8, 0, name.data(), nameBytes, wideName.data(), wideLength);
		}
		SetThreadDescription(GetCurrentThread(), wideName.c_str());

		// Pinned to logical processor 3 as Thread always has, but only where the process may run there: with fewer than
		// 4 logical processors, or a narrower process affinity, the pin would fail and the thread stays unpinned anyway
		constexpr DWORD_PTR PINNED_PROCESSOR = DWORD_PTR(1) << 3;
		DWORD_PTR processMask = 0;
		DWORD_PTR systemMask = 0;
		if (GetProcessAffinityMask(GetCurrentProcess(), &processMask, &systemMask) && (processMask & PINNED_PROCESSOR) != 0)
			SetThreadAffinityMask(GetCurrentThread(), PINNED_PROCESSOR);
#elif defined(__APPLE__)
		// macOS refuses a name of 64 bytes or more outright and leaves the thread unnamed, so it keeps the first 63
		pthread_setname_np(CutThreadName(name, 63).c_str());
#elif defined(__linux__)
		// Linux refuses a name longer than 15 bytes outright, so it keeps the first 15
		pthread_setname_np(pthread_self(), CutThreadName(name, 15).c_str());
#else
		(void)name;
#endif
	}

    void Thread::Join()
    {
        if (m_Thread.joinable())
            m_Thread.join();
    }

    std::thread::id Thread::GetThreadID() const { return m_Thread.get_id(); }

    // -------------------------------------------------------

	ThreadSignal::ThreadSignal(const std::string &name, const bool manualReset) : m_Name(name), m_ManualReset(manualReset)
	{
	}

	void ThreadSignal::Wait() const
	{
		std::unique_lock lock(m_Mutex);
		m_Condition.wait(lock, [this] { return m_Signaled; });
		if (!m_ManualReset)
			m_Signaled = false;
	}

	void ThreadSignal::Signal() const
	{
		std::lock_guard lock(m_Mutex);
		m_Signaled = true;
		if (m_ManualReset)
			m_Condition.notify_all();
		else
			m_Condition.notify_one();
	}

	void ThreadSignal::Reset() const
	{
		std::lock_guard lock(m_Mutex);
		m_Signaled = false;
	}

}

// -------------------------------------------------------
