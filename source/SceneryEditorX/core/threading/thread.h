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
 * thread.h
 * -------------------------------------------------------
 * Created: 22/6/2025
 * -------------------------------------------------------
 */
#pragma once
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

// -------------------------------------------------------

namespace SceneryEditorX
{

	/**
	 * @brief A std::thread with a name that debuggers and profilers show, on Windows, Linux and macOS.
	 */
	class Thread
	{
	public:
        explicit Thread(const std::string &name);

		/**
		 * @brief Starts the thread, which takes this Thread's name and then runs func(args...).
		 *
		 * The new thread names itself before it calls func, because macOS can only name the calling thread. On Windows
		 * every Thread also pins itself to logical processor 3, as Thread always has (the render thread is its only
		 * user), when the process may run on that processor.
		 * @param func The function the thread runs.
		 * @param args The arguments, copied into the thread like std::thread's.
		 */
		template<typename Func, typename... Args>
        void Dispatch(Func &&func, Args &&...args)
		{
			m_Thread = std::thread(
				[name = m_Name](auto &&threadFunc, auto &&...threadArgs)
				{
					NameCurrentThread(name);
					std::invoke(std::forward<decltype(threadFunc)>(threadFunc), std::forward<decltype(threadArgs)>(threadArgs)...);
				},
				std::forward<Func>(func), std::forward<Args>(args)...);
		}

		/**
		 * @brief Sets the name the thread takes when Dispatch() starts it. A thread that is already running keeps the
		 * name it started with: this does not rename it.
		 * @param name The thread's name, in UTF-8.
		 */
		void SetName(const std::string &name);
		void Join();

        [[nodiscard]] std::thread::id GetThreadID() const;

	private:
		/**
		 * @brief Names the calling thread: SetThreadDescription (converted to UTF-16, plus the processor 3 pin where the
		 * process may run there) on Windows, pthread_setname_np on Linux and macOS (at most 15 and 63 bytes, the longest
		 * each takes, cut where a UTF-8 character starts).
		 * @param name The thread's name, in UTF-8.
		 */
		static void NameCurrentThread(const std::string &name);

        std::string m_Name;
        std::thread m_Thread;
	};

    // -------------------------------------------------------

	/**
	 * @brief An event that one thread waits on and another sets, like a Win32 event object, on every platform.
	 *
	 * An auto-reset signal (the default) lets one Wait() through per Signal() and clears itself; a manual-reset signal
	 * stays set, letting every Wait() through, until Reset(). The name is only a label: two signals with the same name
	 * are separate (the Win32 named event this used to be was shared by name, even across processes).
	 */
    class ThreadSignal
    {
    public:
        explicit ThreadSignal(const std::string &name, bool manualReset = false);

		/** @brief Blocks until the signal is set. An auto-reset signal is cleared again as this returns. */
		void Wait() const;

		/** @brief Sets the signal and wakes one waiter (auto-reset) or every waiter (manual-reset). */
        void Signal() const;

		/** @brief Clears the signal. */
        void Reset() const;

		/** @brief The signal's label. */
		[[nodiscard]] const std::string &GetName() const { return m_Name; }

    private:
		std::string m_Name;
		bool m_ManualReset = false;
		mutable std::mutex m_Mutex;
		mutable std::condition_variable m_Condition;
		mutable bool m_Signaled = false;
    };

}

// -------------------------------------------------------
