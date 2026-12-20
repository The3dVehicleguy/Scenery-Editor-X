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
 * AttachmentLoadTests.cpp
 * -------------------------------------------------------
 * Created: 19/12/2026
 * -------------------------------------------------------
 */
#include <catch2/catch_all.hpp>
#include <SceneryEditorX/renderer/attachment_load.h>
#include <cmath>
#include <limits>
#include <string>

using SceneryEditorX::AttachmentLoad;
using SceneryEditorX::GetColorAttachmentLoad;
using SceneryEditorX::GetDepthAttachmentLoad;

namespace Catch
{
	/** @brief Prints an AttachmentLoad by name in failure messages. */
	template <>
	struct StringMaker<AttachmentLoad>
	{
		static std::string convert(const AttachmentLoad load)
		{
			switch (load)
			{
				case AttachmentLoad::Load: return "Load";
				case AttachmentLoad::DontCare: return "DontCare";
				case AttachmentLoad::Clear: return "Clear";
			}
			return "AttachmentLoad(" + std::to_string(static_cast<int>(load)) + ")";
		}
	};
}

namespace
{
	constexpr float kInfinity = std::numeric_limits<float>::infinity();
	constexpr float kLargest = std::numeric_limits<float>::max();
	constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();

	// The sentinel values attachment_load.h defines, spelled out so a change to them shows up here. pipeline_state.h's
	// RHI_COLOR_LOAD and render_data.h's COLOR_LOAD / COLOR_DONT_CARE are built from them.
	static_assert(SceneryEditorX::COLOR_LOAD_ALPHA == -1.0f);
	static_assert(SceneryEditorX::COLOR_LOAD_RED == kInfinity);
	static_assert(SceneryEditorX::COLOR_DONT_CARE_RED == kLargest);
	static_assert(SceneryEditorX::RHI_DEPTH_LOAD == -1.0f && SceneryEditorX::DEPTH_LOAD == SceneryEditorX::RHI_DEPTH_LOAD);
	static_assert(SceneryEditorX::DEPTH_DONT_CARE == kLargest);

	// No value is two sentinels at once, so the order of the checks inside the decisions cannot change an answer
	static_assert(SceneryEditorX::DEPTH_LOAD != SceneryEditorX::DEPTH_DONT_CARE);
	static_assert(SceneryEditorX::COLOR_LOAD_RED != SceneryEditorX::COLOR_DONT_CARE_RED && SceneryEditorX::COLOR_LOAD_RED != 0.0f);

	// Both decisions are constexpr, so a pipeline state's load ops can be checked at compile time too.
	static_assert(GetColorAttachmentLoad(0.0f, 0.0f, 0.0f, -1.0f) == AttachmentLoad::Load);
	static_assert(GetDepthAttachmentLoad(SceneryEditorX::RHI_DEPTH_LOAD) == AttachmentLoad::Load);
}

TEST_CASE("Attachment load: the color sentinels load or let the pass discard, any other color clears", "[environment][attachment-load]")
{
	SECTION("RHI_COLOR_LOAD and the older COLOR_LOAD keep the target")
	{
		CHECK(GetColorAttachmentLoad(0.0f, 0.0f, 0.0f, SceneryEditorX::COLOR_LOAD_ALPHA) == AttachmentLoad::Load);
		CHECK(GetColorAttachmentLoad(SceneryEditorX::COLOR_LOAD_RED, 0.0f, 0.0f, 0.0f) == AttachmentLoad::Load);
	}

	SECTION("COLOR_DONT_CARE lets the pass discard it")
	{
		CHECK(GetColorAttachmentLoad(SceneryEditorX::COLOR_DONT_CARE_RED, 0.0f, 0.0f, 0.0f) == AttachmentLoad::DontCare);
	}

	SECTION("Real colors clear, transparent black (PipelineStateColor's own default) included")
	{
		CHECK(GetColorAttachmentLoad(0.0f, 0.0f, 0.0f, 0.0f) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(0.0f, 0.0f, 0.0f, 1.0f) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(0.2f, 0.3f, 0.4f, 1.0f) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(1.0f, 1.0f, 1.0f, 1.0f) == AttachmentLoad::Clear);
	}

	SECTION("Only exact sentinels count: a color close to one clears")
	{
		// A negative alpha alone is not the load sentinel
		CHECK(GetColorAttachmentLoad(0.0f, 0.0f, 0.0f, -0.5f) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(0.0f, 0.0f, 0.0f, std::nextafter(-1.0f, 0.0f)) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(1.0e-30f, 0.0f, 0.0f, -1.0f) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(0.0f, 0.0f, 1.0f, -1.0f) == AttachmentLoad::Clear);

		// The sentinel reds need the rest of their color to be zero
		CHECK(GetColorAttachmentLoad(kInfinity, 0.0f, 0.0f, -1.0f) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(kInfinity, 0.0f, 0.0f, 1.0f) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(-kInfinity, 0.0f, 0.0f, 0.0f) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(kLargest, 0.0f, 0.0f, 1.0f) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(kLargest, 0.0f, 0.0f, -1.0f) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(kLargest, 1.0f, 0.0f, 0.0f) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(std::nextafter(kLargest, 0.0f), 0.0f, 0.0f, 0.0f) == AttachmentLoad::Clear);
	}
}

TEST_CASE("Attachment load: components compare as floats do, -0 equal to 0 and NaN equal to nothing", "[environment][attachment-load]")
{
	SECTION("-0 matches 0")
	{
		CHECK(GetColorAttachmentLoad(-0.0f, -0.0f, -0.0f, -1.0f) == AttachmentLoad::Load);
		CHECK(GetColorAttachmentLoad(kInfinity, -0.0f, 0.0f, -0.0f) == AttachmentLoad::Load);
		CHECK(GetColorAttachmentLoad(kLargest, 0.0f, -0.0f, -0.0f) == AttachmentLoad::DontCare);
		CHECK(GetColorAttachmentLoad(-0.0f, 0.0f, 0.0f, -0.0f) == AttachmentLoad::Clear);
	}

	SECTION("A NaN anywhere makes a color to clear to, never a sentinel")
	{
		CHECK(GetColorAttachmentLoad(kNaN, 0.0f, 0.0f, -1.0f) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(0.0f, kNaN, 0.0f, -1.0f) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(0.0f, 0.0f, kNaN, -1.0f) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(0.0f, 0.0f, 0.0f, kNaN) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(kLargest, 0.0f, 0.0f, kNaN) == AttachmentLoad::Clear);
		CHECK(GetColorAttachmentLoad(kInfinity, kNaN, 0.0f, 0.0f) == AttachmentLoad::Clear);
		CHECK(GetDepthAttachmentLoad(kNaN) == AttachmentLoad::Clear);
	}
}

TEST_CASE("Attachment load: the depth sentinels load or let the pass discard, any other depth clears", "[environment][attachment-load]")
{
	CHECK(GetDepthAttachmentLoad(SceneryEditorX::RHI_DEPTH_LOAD) == AttachmentLoad::Load);
	CHECK(GetDepthAttachmentLoad(SceneryEditorX::DEPTH_LOAD) == AttachmentLoad::Load);
	CHECK(GetDepthAttachmentLoad(SceneryEditorX::DEPTH_DONT_CARE) == AttachmentLoad::DontCare);

	// 0 is the far plane of SEDX's reverse-Z depth, the value every depth pass clears to
	CHECK(GetDepthAttachmentLoad(0.0f) == AttachmentLoad::Clear);
	CHECK(GetDepthAttachmentLoad(-0.0f) == AttachmentLoad::Clear);
	CHECK(GetDepthAttachmentLoad(1.0f) == AttachmentLoad::Clear);
	CHECK(GetDepthAttachmentLoad(0.5f) == AttachmentLoad::Clear);

	// Close is not enough
	CHECK(GetDepthAttachmentLoad(std::nextafter(-1.0f, 0.0f)) == AttachmentLoad::Clear);
	CHECK(GetDepthAttachmentLoad(std::nextafter(-1.0f, -2.0f)) == AttachmentLoad::Clear);
	CHECK(GetDepthAttachmentLoad(std::nextafter(kLargest, 0.0f)) == AttachmentLoad::Clear);
	CHECK(GetDepthAttachmentLoad(kInfinity) == AttachmentLoad::Clear);
	CHECK(GetDepthAttachmentLoad(-kInfinity) == AttachmentLoad::Clear);
}
