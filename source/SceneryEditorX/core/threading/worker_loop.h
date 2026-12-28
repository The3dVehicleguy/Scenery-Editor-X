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
 * worker_loop.h
 * -------------------------------------------------------
 * Created: 28/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <exception>
#include <thread>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX
{

	/**
	 * @brief Calls work(i) once for every i below count, on this thread and up to seven others, and returns when all are done.
	 *
	 * For a few heavy jobs, such as decoding textures. A thread that can't be started (out of memory, or too many of them) is
	 * done without: those that run take its share. An exception from work ends the loop early and is thrown here once every
	 * thread has stopped; it never reaches the end of a thread, which would end the program.
	 *
	 * Standard library only: source/Tests/environment_tests/RenderThreadTests.cpp tests it.
	 *
	 * @tparam ThreadType What runs the others' share: std::thread, or a test's stand-in for one that can't be started.
	 * @param count How many calls to make.
	 * @param work Called as work(size_t) from several threads at once.
	 */
	template <typename ThreadType = std::thread, typename Work>
	void RunOnWorkers(const size_t count, const Work &work)
	{
		std::atomic<size_t> next{ 0 };
		std::atomic<bool> failed{ false };
		std::exception_ptr failure;		// Written by the first thread that fails, read after the last has stopped
		const auto run = [&]() noexcept
		{
			try
			{
				for (size_t i = next++; i < count && !failed; i = next++)
					work(i);
			}
			catch (...)
			{
				if (!failed.exchange(true))
					failure = std::current_exception();
			}
		};

		const size_t wanted = std::min(count, std::clamp<size_t>(std::thread::hardware_concurrency(), 1, 8));
		std::vector<ThreadType> others;
		try
		{
			others.reserve(wanted);
			while (others.size() + 1 < wanted)
				others.emplace_back(run);
		}
		catch (const std::exception &)
		{
			// The ones that did start, and this one, do it all
		}
		run();
		for (ThreadType &other : others)
			other.join();
		if (failure)
			std::rethrow_exception(failure);
	}
}

// -------------------------------------------------------
