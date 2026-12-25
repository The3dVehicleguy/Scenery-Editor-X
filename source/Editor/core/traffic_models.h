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
 * traffic_models.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include "viewport_view.h"
#include <cstdint>
#include <string>
#include <vector>
#include <SceneryEditorX/xplane/xp_traffic_sim.h>

// -------------------------------------------------------

namespace SceneryEditorX::TrafficModels
{
	/**
	 * The X-Plane library aircraft that show a traffic run in the scene (issue #145). They sit below a root entity of
	 * their own, so the open project never adopts them as its items. An aircraft that is gone leaves its model for the
	 * next one of its kind: destroying entities makes every placed object look its own up again. Adding entities makes the
	 * renderer and the panels go through the whole scene once, a fifth of a second at an airport the size of KDEN, so
	 * models are added many at a time, with spares of every kind a run may bring. Main thread only.
	 */

	/** @brief An aircraft to show. */
	struct Aircraft
	{
		uint32_t id = 0;				// XPlane::TrafficAircraft::id
		XPlane::AircraftType type;
		std::string operation;			// Its ramp start's operation type
		std::string airline;			// Lowercase code: its livery, where the library has one of it
		Point3 position;				// The nose wheel's
		double heading = 0.0;			// Degrees, true
		double pitch = 0.0;				// Degrees, nose up
	};

	/**
	 * @brief Shows these aircraft and no others. One without a model in the library, or whose model still loads, isn't drawn.
	 * @param aircraft The aircraft to show.
	 * @param possible What may come (TrafficSimulation::GetPossibleAircraft): models of these are kept ready.
	 */
	void Show(const std::vector<Aircraft> &aircraft, const std::vector<XPlane::AircraftUse> &possible);

	/** @brief True when an aircraft's model is in the scene and loaded. */
	bool IsDrawn(uint32_t id);

	/** @brief The library object an aircraft is shown as, "" while it has no model. */
	std::string GetModel(uint32_t id);

	/** @brief The aircraft an entity belongs to, 0 for none. */
	uint32_t FindAircraft(uint64_t entity);

	/** @brief True for the models' root and everything below it: not the scenery's, so neither listed nor selected. */
	bool Contains(uint64_t entity);

	/** @brief Takes all of them out of the scene. */
	void Clear();
}

// -------------------------------------------------------
