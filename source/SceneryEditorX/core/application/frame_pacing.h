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
 * frame_pacing.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <chrono>

// -------------------------------------------------------

/**
 * @brief When the main loop runs a frame and when it waits for an event instead.
 *
 * The main loop polls the window's events on every pass and then asks GetEventWait() what the pass is for. While the main
 * window shows, every pass is a frame. Minimized, the loop waits for events in the operating system, so the editor uses
 * next to no processor time and still answers a restore or a close at once.
 *
 * Standard library only, the same on Windows, Linux and macOS, so the unit suites test it without a window
 * (source/Tests/environment_tests/FramePacingTests.cpp).
 */
namespace SceneryEditorX::FramePacing
{
	/**
	 * @brief Time between two frames while the main window is minimized and no other window of the editor shows.
	 *
	 * Autosave, airport loads, Scenery Gateway transfers and the update check all advance inside a frame, so frames slow
	 * down but never stop.
	 */
	inline constexpr std::chrono::milliseconds MINIMIZED_FRAME_INTERVAL{1000};

	/** @brief What a pass of the main loop knows once it has handled the window's events. */
	struct LoopState
	{
		bool closing = false;							// The loop ends after this pass
		bool minimized = false;							// The main window is minimized
		bool panelWindowShowing = false;				// A panel dragged out of the main window still shows in its own window
		std::chrono::nanoseconds sinceLastFrame{0};		// Since the last frame was handed to the render thread
	};

	/**
	 * @brief How long the main loop waits for an event before it goes round again.
	 * @param state The pass's state, read after its events were handled.
	 * @return Zero when this pass runs a frame, otherwise the time until the next frame is due (rounded up, so the loop
	 * never spins through a last fraction of a millisecond).
	 */
	[[nodiscard]] constexpr std::chrono::milliseconds GetEventWait(const LoopState &state)
	{
		const bool showing = !state.minimized || state.panelWindowShowing;
		if (state.closing || showing || state.sinceLastFrame >= MINIMIZED_FRAME_INTERVAL)
			return std::chrono::milliseconds::zero();
		return std::chrono::ceil<std::chrono::milliseconds>(MINIMIZED_FRAME_INTERVAL - state.sinceLastFrame);
	}
}

// -------------------------------------------------------
