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
 * FramePacingTests.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include <catch2/catch_all.hpp>
#include <SceneryEditorX/core/application/frame_pacing.h>
#include <chrono>

// -------------------------------------------------------

using namespace std::chrono_literals;
using SceneryEditorX::FramePacing::GetEventWait;
using SceneryEditorX::FramePacing::LoopState;
using SceneryEditorX::FramePacing::MINIMIZED_FRAME_INTERVAL;

// -------------------------------------------------------

TEST_CASE("Frame pacing: every pass is a frame while the main window shows", "[environment][frame-pacing]")
{
	CHECK(GetEventWait({}) == 0ms);
	CHECK(GetEventWait({ .sinceLastFrame = 5ms }) == 0ms);
	CHECK(GetEventWait({ .sinceLastFrame = 1h }) == 0ms);
}

TEST_CASE("Frame pacing: minimized, the loop waits for events until the next frame is due", "[environment][frame-pacing]")
{
	CHECK(GetEventWait({ .minimized = true }) == MINIMIZED_FRAME_INTERVAL);
	CHECK(GetEventWait({ .minimized = true, .sinceLastFrame = 400ms }) == MINIMIZED_FRAME_INTERVAL - 400ms);

	// The last fraction of a millisecond is still a wait, not a pass that spins
	CHECK(GetEventWait({ .minimized = true, .sinceLastFrame = MINIMIZED_FRAME_INTERVAL - 1ns }) == 1ms);

	// Due, or overdue after the computer slept: a frame
	CHECK(GetEventWait({ .minimized = true, .sinceLastFrame = MINIMIZED_FRAME_INTERVAL }) == 0ms);
	CHECK(GetEventWait({ .minimized = true, .sinceLastFrame = 8h }) == 0ms);
}

TEST_CASE("Frame pacing: a detached panel's window keeps full frames going", "[environment][frame-pacing]")
{
	CHECK(GetEventWait({ .minimized = true, .panelWindowShowing = true }) == 0ms);
	CHECK(GetEventWait({ .minimized = false, .panelWindowShowing = true }) == 0ms);
}

TEST_CASE("Frame pacing: a close while minimized isn't waited out", "[environment][frame-pacing]")
{
	CHECK(GetEventWait({ .closing = true, .minimized = true }) == 0ms);
}

TEST_CASE("Frame pacing: a minimized minute is a frame a second and a restore is a frame at once", "[environment][frame-pacing]")
{
	// The main loop's passes on a made-up clock: a frame takes 40 ms, a wait ends when it is over or an event arrives
	constexpr auto FRAME_TIME = 40ms;
	constexpr auto RESTORED_AT = 60800ms;	// In a wait: the 58th frame ends at 60.32 s

	std::chrono::milliseconds now = 0ms;
	std::chrono::milliseconds lastFrame = 0ms;
	int frames = 0;
	int passes = 0;
	bool minimized = true;
	while (minimized && passes < 10000)
	{
		++passes;
		minimized = now < RESTORED_AT;	// The events are polled before the pass decides
		const auto wait = GetEventWait({ .minimized = minimized, .sinceLastFrame = now - lastFrame });
		if (wait == 0ms)
		{
			++frames;
			now += FRAME_TIME;
			lastFrame = now;
		}
		else
		{
			now = now < RESTORED_AT && now + wait > RESTORED_AT ? RESTORED_AT : now + wait;
		}
	}

	CHECK_FALSE(minimized);
	CHECK(now == RESTORED_AT + FRAME_TIME);	// The pass that saw the restore ran a frame, without waiting first
	CHECK(frames == 59);					// One every 1.04 s, and the restored window's
	CHECK(passes == 2 * frames);			// One wait before each frame: nothing spins
}
