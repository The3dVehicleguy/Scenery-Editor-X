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
 * traffic_overlay.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include "viewport_view.h"
#include <cstdint>
#include <SceneryEditorX/xplane/xp_taxi_graph.h>
#include <SceneryEditorX/xplane/xp_traffic_sim.h>
#include <string>

// -------------------------------------------------------

namespace SceneryEditorX::TrafficOverlay
{
	/**
	 * The airport's traffic setup drawn over the viewport's image (issue #145): taxi lines colored by the aircraft size
	 * they take with arrows along one-way ones, active zones beside them, truck routes, the tested taxi route with the
	 * places it holds short, and markers of what the traffic checks found. What is drawn: EditorTraffic::GetOverlays().
	 * Over it the traffic that plays (TrafficPlayer): aircraft without a model as flat shapes, names, the picked one's way.
	 * Colored by airline (EditorTraffic::Overlays::airlines), ramp starts are marked and labeled with their airlines too.
	 */

	/** @brief The color of a taxi line for aircraft up to a size (XPlane::GetWidthClass), as the panel's legend shows it. */
	ImVec4 GetWidthColor(int widthClass);

	/** @brief The color of an active zone. */
	ImVec4 GetZoneColor(XPlane::ActiveZoneKind kind);

	ImVec4 GetTruckColor();

	/** @brief An airline's color at the open airport, gray for "". */
	ImVec4 GetAirlineColor(const std::string &airline);

	/** @brief The color of an aircraft that leaves, comes in or is parked, or its airline's, as the panel's list shows it. */
	ImVec4 GetAircraftColor(XPlane::TrafficPhase phase, bool departing, const std::string &airline);

	/** @brief The aircraft under the mouse when the overlay was last drawn, 0 for none. */
	uint32_t GetHoveredAircraft();

	/** @brief Draws the overlay into the current window, clipped to the image. @param hovered True while the mouse is over the image and free: markers show what they are about. */
	void Draw(const ViewportView &view, bool hovered);
}

// -------------------------------------------------------
