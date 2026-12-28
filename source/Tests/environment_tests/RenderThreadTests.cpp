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
 * RenderThreadTests.cpp
 * -------------------------------------------------------
 * Created: 19/12/2026
 * -------------------------------------------------------
 */

// The frame hand-off between the main thread and the render thread (core/threading/render_handoff.h), the Thread /
// ThreadSignal helpers (core/threading/thread.cpp) and the loop over a few threads (core/threading/worker_loop.h), on whichever platform the suite runs. Worker threads never call
// Catch2's assertions (they are not thread-safe in this build): they count what they saw, and the main thread checks
// the counts after join().

#include <catch2/catch_all.hpp>
#include <SceneryEditorX/core/threading/render_handoff.h>
#include <SceneryEditorX/core/threading/thread.h>
#include <SceneryEditorX/core/threading/worker_loop.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <new>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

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

using SceneryEditorX::RenderHandoff;
using SceneryEditorX::RunOnWorkers;
using SceneryEditorX::Thread;
using SceneryEditorX::ThreadSignal;
using State = RenderHandoff::State;

namespace
{
	/** @brief Long enough for a thread that wrongly got through a wait to have shown it. */
	constexpr auto SETTLE_TIME = std::chrono::milliseconds(20);

	/**
	 * @brief The calling thread's name as the platform reports it.
	 * @return The name, or an empty string where the platform can't say.
	 */
	std::string GetCurrentThreadName()
	{
#if defined(_WIN32)
		PWSTR description = nullptr;
		if (FAILED(GetThreadDescription(GetCurrentThread(), &description)))
			return {};
		// Back to UTF-8, to compare with the name Thread was given
		std::string name;
		const int length = WideCharToMultiByte(CP_UTF8, 0, description, -1, nullptr, 0, nullptr, nullptr);
		if (length > 1)
		{
			name.resize(static_cast<size_t>(length - 1));
			WideCharToMultiByte(CP_UTF8, 0, description, -1, name.data(), length, nullptr, nullptr);
		}
		LocalFree(description);
		return name;
#elif defined(__linux__) || defined(__APPLE__)
		char name[64] = {};
		if (pthread_getname_np(pthread_self(), name, sizeof(name)) != 0)
			return {};
		return name;
#else
		return {};
#endif
	}

	/**
	 * @brief Waits up to a second for a counter to reach a value.
	 * @param counter The counter another thread raises.
	 * @param value The value to wait for.
	 * @return Whether the counter reached it.
	 */
	bool WaitForCount(const std::atomic<int> &counter, const int value)
	{
		for (int attempt = 0; attempt < 1000 && counter.load() < value; ++attempt)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		return counter.load() >= value;
	}
}

// -------------------------------------------------------

TEST_CASE("Render hand-off: starts idle and moves between states on one thread", "[environment][render-thread]")
{
	RenderHandoff handoff;
	CHECK(handoff.GetState() == State::Idle);

	// A wait for the state it is in returns at once
	handoff.Wait(State::Idle);

	handoff.Set(State::Kick);
	CHECK(handoff.GetState() == State::Kick);
	handoff.WaitAndSet(State::Kick, State::Busy);
	CHECK(handoff.GetState() == State::Busy);
	handoff.Set(State::Idle);
	CHECK(handoff.GetState() == State::Idle);
}

TEST_CASE("Render hand-off: WaitAndSet waits for its state", "[environment][render-thread]")
{
	RenderHandoff handoff;
	std::atomic<bool> tookKick = false;

	std::thread renderThread([&] {
		handoff.WaitAndSet(State::Kick, State::Busy);
		tookKick = true;
	});

	std::this_thread::sleep_for(SETTLE_TIME);
	CHECK_FALSE(tookKick.load());
	CHECK(handoff.GetState() == State::Idle);

	handoff.Set(State::Kick);
	handoff.Wait(State::Busy);
	renderThread.join();
	CHECK(tookKick.load());
	CHECK(handoff.GetState() == State::Busy);
}

TEST_CASE("Render hand-off: a change wakes every thread waiting for it", "[environment][render-thread]")
{
	RenderHandoff handoff;
	std::atomic<int> woken = 0;

	std::vector<std::thread> waiters;
	for (int index = 0; index < 4; ++index)
	{
		waiters.emplace_back([&] {
			handoff.Wait(State::Kick);
			++woken;
		});
	}

	std::this_thread::sleep_for(SETTLE_TIME);
	CHECK(woken.load() == 0);

	// One Set() lets all four through: a hand-off that woke only one waiter would never return here
	handoff.Set(State::Kick);
	for (std::thread &waiter : waiters)
		waiter.join();
	CHECK(woken.load() == 4);
}

TEST_CASE("Render hand-off: frames alternate and each side sees the other's writes", "[environment][render-thread]")
{
	// The editor's protocol: the main thread waits for Idle, builds a frame and sets Kick; the render thread takes the
	// Kick (Kick -> Busy), renders and sets Idle. The frame data below is plain memory: only the hand-off orders it.
	constexpr uint32_t FRAMES = 20000;

	RenderHandoff handoff;
	std::atomic<bool> rendering = false;
	bool stopRequested = false;
	uint64_t frameInput = 0;
	uint64_t frameOutput = 0;

	uint32_t framesRendered = 0;
	uint32_t wrongInputs = 0;
	uint32_t overlaps = 0;
	uint32_t wrongOutputs = 0;

	std::thread renderThread([&] {
		while (true)
		{
			handoff.WaitAndSet(State::Kick, State::Busy);
			// Read after the kick is taken, so the request and the kick that carries it arrive together
			const bool stopping = stopRequested;
			rendering = true;
			if (frameInput != framesRendered + 1u)
				++wrongInputs;
			frameOutput = frameInput * 3u + 1u;
			++framesRendered;
			rendering = false;
			handoff.Set(State::Idle);
			if (stopping)
				break;
		}
	});

	for (uint32_t frame = 1; frame <= FRAMES + 1u; ++frame)
	{
		handoff.Wait(State::Idle);
		if (rendering.load())
			++overlaps;
		if (frame > 1u && frameOutput != (frame - 1u) * 3ull + 1u)
			++wrongOutputs;

		frameInput = frame;
		stopRequested = frame == FRAMES + 1u;
		handoff.Set(State::Kick);
	}
	handoff.Wait(State::Idle);
	renderThread.join();

	CHECK(framesRendered == FRAMES + 1u);
	CHECK(wrongInputs == 0u);
	CHECK(overlaps == 0u);
	CHECK(wrongOutputs == 0u);
	CHECK(frameOutput == (FRAMES + 1ull) * 3ull + 1u);
	CHECK(handoff.GetState() == State::Idle);
}

TEST_CASE("Render hand-off: a stop that comes between frames still gets its last frame", "[environment][render-thread]")
{
	// RenderThread::Terminate() clears the running flag and then kicks one last frame. The render thread may be between
	// frames then, past its Set(Idle) but not yet waiting. It reads the flag only once it has taken a kick, as
	// Renderer::WaitAndRender does, so it takes that kick and answers with Idle. A render thread that read the flag
	// before waiting would leave without the kick, and Terminate() would wait for Idle forever.
	RenderHandoff handoff;
	std::atomic<bool> isRunning = true;
	ThreadSignal resume("between frames");
	std::atomic<int> framesRendered = 0;

	std::thread renderThread([&] {
		bool keepRunning = true;
		while (keepRunning)
		{
			handoff.WaitAndSet(State::Kick, State::Busy);
			keepRunning = isRunning.load();
			++framesRendered;
			handoff.Set(State::Idle);
			// Held between frames after the first one until the main thread has stopped and kicked
			if (framesRendered.load() == 1)
				resume.Wait();
		}
	});

	// One ordinary frame
	handoff.Set(State::Kick);
	handoff.Wait(State::Idle);

	// Terminate(): the flag, then the last kick, while the render thread is between frames
	isRunning = false;
	handoff.Set(State::Kick);
	resume.Signal();

	// Polled with a deadline rather than Wait(State::Idle), so a lost kick fails the test instead of hanging it
	bool lastFrameDone = false;
	for (int attempt = 0; attempt < 2000 && !lastFrameDone; ++attempt)
	{
		lastFrameDone = framesRendered.load() == 2 && handoff.GetState() == State::Idle;
		if (!lastFrameDone)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	renderThread.join();

	CHECK(lastFrameDone);
	CHECK(framesRendered.load() == 2);
	CHECK(handoff.GetState() == State::Idle);
}

// -------------------------------------------------------

TEST_CASE("Thread: Dispatch runs the function with its arguments and names the thread", "[environment][render-thread]")
{
	const std::string threadName = "SEDX test thread name";
	int copiedValue = 0;
	int referencedValue = 0;
	std::thread::id insideId;
	std::string insideName;

	Thread thread(threadName);
	thread.Dispatch(
		[&](const int value, int &target) {
			copiedValue = value;
			target = value * 2;
			insideId = std::this_thread::get_id();
			insideName = GetCurrentThreadName();
		},
		21, std::ref(referencedValue));
	const std::thread::id dispatchedId = thread.GetThreadID();
	thread.Join();

	CHECK(copiedValue == 21);
	CHECK(referencedValue == 42);
	CHECK(insideId == dispatchedId);
	CHECK(insideId != std::this_thread::get_id());

#if defined(__linux__)
	// Linux keeps 15 bytes of a thread's name
	CHECK(insideName == threadName.substr(0, 15));
#elif defined(_WIN32) || defined(__APPLE__)
	CHECK(insideName == threadName);
#endif

	// Join() on a joined thread does nothing
	thread.Join();
}

TEST_CASE("Thread: a name cut to Linux's 15 bytes keeps whole UTF-8 characters", "[environment][render-thread]")
{
	// "e" with an acute accent (two bytes, C3 A9) sits on bytes 14 and 15: a plain 15-byte cut would keep half of it
	const std::string threadName = "Render thread \xC3\xA9!";
	REQUIRE(threadName.size() == 17u);

	std::string insideName;
	Thread thread(threadName);
	thread.Dispatch([&] { insideName = GetCurrentThreadName(); });
	thread.Join();

#if defined(__linux__)
	CHECK(insideName == "Render thread ");
#elif defined(_WIN32) || defined(__APPLE__)
	// Kept whole: Windows converts it to UTF-16 and back
	CHECK(insideName == threadName);
#endif
}

TEST_CASE("Thread: a name cut to macOS's 63 bytes keeps whole UTF-8 characters", "[environment][render-thread]")
{
	// 62 letters, then "e" with an acute accent (C3 A9) on bytes 63 and 64: macOS leaves a thread unnamed when its name
	// has 64 bytes or more, and a plain 63-byte cut would keep half of the accented letter
	const std::string letters(62, 'a');
	const std::string threadName = letters + "\xC3\xA9xyz";
	REQUIRE(threadName.size() == 67u);

	std::string insideName;
	Thread thread(threadName);
	thread.Dispatch([&] { insideName = GetCurrentThreadName(); });
	thread.Join();

#if defined(__APPLE__)
	CHECK(insideName == letters);
#elif defined(__linux__)
	CHECK(insideName == letters.substr(0, 15));
#elif defined(_WIN32)
	CHECK(insideName == threadName);
#endif
}

TEST_CASE("Thread: SetName names the next thread Dispatch starts", "[environment][render-thread]")
{
	std::string insideName;
	Thread thread("First name");
	thread.SetName("Second name");
	thread.Dispatch([&] { insideName = GetCurrentThreadName(); });
	thread.Join();

#if defined(_WIN32) || defined(__linux__) || defined(__APPLE__)
	CHECK(insideName == "Second name");
#endif
}

// -------------------------------------------------------

TEST_CASE("ThreadSignal: an auto-reset signal lets one wait through per Signal", "[environment][render-thread]")
{
	ThreadSignal signal("auto-reset");
	CHECK(signal.GetName() == "auto-reset");

	// Set before anyone waits: the next Wait() returns and clears it
	signal.Signal();
	signal.Wait();

	std::atomic<int> passed = 0;
	std::thread first([&] { signal.Wait(); ++passed; });
	std::thread second([&] { signal.Wait(); ++passed; });

	std::this_thread::sleep_for(SETTLE_TIME);
	CHECK(passed.load() == 0);

	signal.Signal();
	CHECK(WaitForCount(passed, 1));
	std::this_thread::sleep_for(SETTLE_TIME);
	CHECK(passed.load() == 1);

	signal.Signal();
	first.join();
	second.join();
	CHECK(passed.load() == 2);
}

TEST_CASE("ThreadSignal: two auto-reset signals pass turns back and forth", "[environment][render-thread]")
{
	constexpr int ROUNDS = 2000;
	ThreadSignal ping("ping");
	ThreadSignal pong("pong");
	int turn = 0;
	int wrongTurns = 0;

	std::thread other([&] {
		for (int round = 0; round < ROUNDS; ++round)
		{
			ping.Wait();
			if (turn != round * 2 + 1)
				++wrongTurns;
			++turn;
			pong.Signal();
		}
	});

	for (int round = 0; round < ROUNDS; ++round)
	{
		if (turn != round * 2)
			++wrongTurns;
		++turn;
		ping.Signal();
		pong.Wait();
	}
	other.join();

	CHECK(turn == ROUNDS * 2);
	CHECK(wrongTurns == 0);
}

TEST_CASE("ThreadSignal: a manual-reset signal stays set until Reset", "[environment][render-thread]")
{
	ThreadSignal gate("gate", true);

	// Set, it lets any number of waits through
	gate.Signal();
	gate.Wait();
	gate.Wait();

	gate.Reset();
	std::atomic<int> passed = 0;
	std::vector<std::thread> waiters;
	for (int index = 0; index < 4; ++index)
	{
		waiters.emplace_back([&] {
			gate.Wait();
			++passed;
		});
	}

	std::this_thread::sleep_for(SETTLE_TIME);
	CHECK(passed.load() == 0);

	gate.Signal();
	for (std::thread &waiter : waiters)
		waiter.join();
	CHECK(passed.load() == 4);
}

namespace
{
	/** @brief A thread that can only be started so many times: the next one throws, as std::thread does out of resources. */
	class ScarceThread
	{
	public:
		template <typename Function>
		explicit ScarceThread(const Function &function)
		{
			if (s_Left-- <= 0)
				throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
			++s_Started;
			m_Thread = std::thread(function);
		}

		void join() { m_Thread.join(); }

		static inline int s_Left = 0;
		static inline int s_Started = 0;

	private:
		std::thread m_Thread;
	};
}

TEST_CASE("Worker loop: every index is worked on once", "[environment][render-thread][worker-loop]")
{
	for (const size_t count : { 0u, 1u, 3u, 8u, 1000u })
	{
		std::vector<std::atomic<int>> calls(count);
		RunOnWorkers(count, [&calls](const size_t i) { ++calls[i]; });
		size_t once = 0;
		for (const std::atomic<int> &call : calls)
			once += call == 1 ? 1 : 0;
		CHECK(once == count);
	}
}

TEST_CASE("Worker loop: threads that can't be started are done without", "[environment][render-thread][worker-loop]")
{
	for (const int left : { 0, 1, 2 })
	{
		ScarceThread::s_Left = left;
		ScarceThread::s_Started = 0;
		std::vector<std::atomic<int>> calls(500);
		CHECK_NOTHROW(RunOnWorkers<ScarceThread>(calls.size(), [&calls](const size_t i) { ++calls[i]; }));
		size_t once = 0;
		for (const std::atomic<int> &call : calls)
			once += call == 1 ? 1 : 0;
		CHECK(once == calls.size());
		CHECK(ScarceThread::s_Started <= left);
	}
}

TEST_CASE("Worker loop: an exception ends the loop and comes back to the caller", "[environment][render-thread][worker-loop]")
{
	std::atomic<size_t> calls = 0;
	const auto work = [&calls](const size_t i)
	{
		++calls;
		if (i == 10)
			throw std::bad_alloc();
		std::this_thread::sleep_for(std::chrono::microseconds(100));
	};
	CHECK_THROWS_AS(RunOnWorkers(100000, work), std::bad_alloc);
	CHECK(calls.load() < 100000);

	// Every thread fails: one exception is passed on
	CHECK_THROWS_AS(RunOnWorkers(100, [](size_t) { throw std::runtime_error("no"); }), std::runtime_error);
}
