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
 * lighting_stage.h
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include <cstdint>
#include <filesystem>
#include <SceneryEditorX/xplane/xp_object.h>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	struct XPlaneObjectComponent;
}

namespace SceneryEditorX::LightingStage
{
	/**
	 * The Lighting Editor's stage (issue #110): a "Lighting Editor" root entity at the scene origin holding the object
	 * being edited and a plain lit ground for its spill to land on. Everything else is hidden while it shows
	 * (EditorVisibility::SetStage). The object sits under the root, not at the top of the scene, so the open project
	 * never adopts it as one of its items. Main thread only.
	 */

	/* @brief Creates the stage root and its ground (nothing when they exist). False without an active scene. */
	bool Create();

	/* @brief Destroys the stage, its object and its ground (and releases the ground's mesh and material). */
	void Destroy();

	[[nodiscard]] bool Exists();

	/* @brief The stage root's UUID (0 when there is none). */
	[[nodiscard]] uint64_t GetRoot();

	/* @brief The object placement's root UUID (0 when none shows). */
	[[nodiscard]] uint64_t GetObject();

	/* @brief The object placement's component (nullptr when none shows). */
	XPlane::XPlaneObjectComponent *GetObjectComponent();

	/**
	 * @brief Shows an asset on the stage: the first time a placement at the origin (every LOD drawn, not on the terrain),
	 * after that the same placement with its asset swapped (SceneObjects::ReplaceAsset), keeping its dataref overrides.
	 * Pass a ready asset so nothing goes blank while it loads.
	 */
	bool Show(const std::filesystem::path &file, const Ref<XPlane::ObjectAsset> &asset);

	/* @brief Removes the object placement (the stage and ground stay). */
	void ClearObject();

	/* @brief The ground under the object: shown by default. */
	void SetGroundVisible(bool visible);
	[[nodiscard]] bool IsGroundVisible();
}

// -------------------------------------------------------
