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
 * traffic_overlay.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "traffic_overlay.h"
#include "editor_airports.h"
#include "editor_theme.h"
#include "editor_traffic.h"
#include "traffic_models.h"
#include "traffic_player.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <SceneryEditorX/core/frame_profiler.h>
#include <SceneryEditorX/i18n/tr.h>

// -------------------------------------------------------

namespace SceneryEditorX::TrafficOverlay
{
	using namespace XPlane;

	namespace
	{
		constexpr double NEAR_CLIP = 0.5;			// Meters in front of the eye where lines are cut
		constexpr float ARROW_SPACING = 110.0f;		// Pixels between a one-way line's arrows
		constexpr float MARKER_RADIUS = 8.0f;

		constexpr ImVec4 CASING = { 0.05f, 0.05f, 0.05f, 0.75f };	// Behind lines: they stay readable on snow, grass and concrete
		constexpr ImVec4 ROUTE = { 1.0f, 0.85f, 0.10f, 1.0f };
		constexpr float SMALLEST_AIRCRAFT = 14.0f;	// Pixels an aircraft is long at least

		uint32_t s_HoveredAircraft = 0;

		double Depth(const ViewportView &view, const Point3 &p)
		{
			return (p.x - view.eye.x) * view.forward.x + (p.y - view.eye.y) * view.forward.y + (p.z - view.eye.z) * view.forward.z;
		}

		/** @brief One piece of a line on screen. */
		struct Piece
		{
			ImVec2 a, b;
		};

		/** @brief A piece of a ground line on screen, cut where it passes the camera. False when none of it can show. */
		bool Project(const ViewportView &view, Point3 a, Point3 b, Piece &piece)
		{
			if (!view.orthographic)
			{
				const double nearest = view.nearPlane + NEAR_CLIP;
				const double da = Depth(view, a), db = Depth(view, b);
				if (da < nearest && db < nearest)
					return false;
				if (da < nearest || db < nearest)
				{
					const double t = (nearest - da) / (db - da);
					(da < nearest ? a : b) = { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
				}
			}
			if (!view.WorldToScreen(a, piece.a) || !view.WorldToScreen(b, piece.b))
				return false;
			const ImVec2 min = view.imageMin, max(view.imageMin.x + view.imageSize.x, view.imageMin.y + view.imageSize.y);
			constexpr float MARGIN = 16.0f;
			return std::max(piece.a.x, piece.b.x) > min.x - MARGIN && std::min(piece.a.x, piece.b.x) < max.x + MARGIN &&
				std::max(piece.a.y, piece.b.y) > min.y - MARGIN && std::min(piece.a.y, piece.b.y) < max.y + MARGIN;
		}

		std::vector<Piece> ProjectLine(const ViewportView &view, const std::vector<Point3> &points)
		{
			std::vector<Piece> pieces;
			for (size_t i = 0; i + 1 < points.size(); ++i)
			{
				if (Piece piece; Project(view, points[i], points[i + 1], piece))
					pieces.push_back(piece);
			}
			return pieces;
		}

		/** @brief Draws pieces, moved sideways (to the right of their direction) by some pixels. */
		void DrawPieces(ImDrawList *draw, const std::vector<Piece> &pieces, const ImU32 color, const float thickness, const float side = 0.0f)
		{
			for (const Piece &piece : pieces)
			{
				ImVec2 offset(0.0f, 0.0f);
				if (side != 0.0f)
				{
					const float dx = piece.b.x - piece.a.x, dy = piece.b.y - piece.a.y;
					const float length = std::max(1e-3f, std::sqrt(dx * dx + dy * dy));
					offset = ImVec2(-dy / length * side, dx / length * side);
				}
				draw->AddLine(ImVec2(piece.a.x + offset.x, piece.a.y + offset.y), ImVec2(piece.b.x + offset.x, piece.b.y + offset.y), color, thickness);
			}
		}

		/** @brief Arrowheads along pieces, every `spacing` pixels and at least one on a line long enough to read. */
		void DrawArrows(ImDrawList *draw, const std::vector<Piece> &pieces, const ImU32 color, const ImU32 casing, const float size, const float spacing)
		{
			float total = 0.0f;
			for (const Piece &piece : pieces)
				total += std::hypot(piece.b.x - piece.a.x, piece.b.y - piece.a.y);
			if (total < size * 3.0f)
				return;
			const int count = std::max(1, static_cast<int>(total / spacing));
			float next = total / static_cast<float>(count) * 0.5f, passed = 0.0f;
			for (const Piece &piece : pieces)
			{
				const float dx = piece.b.x - piece.a.x, dy = piece.b.y - piece.a.y;
				const float length = std::sqrt(dx * dx + dy * dy);
				for (; length > 1e-3f && next <= passed + length; next += total / static_cast<float>(count))
				{
					const float t = (next - passed) / length;
					const ImVec2 at(piece.a.x + dx * t, piece.a.y + dy * t), along(dx / length, dy / length);
					const auto triangle = [&](const float s, const ImU32 fill)
					{
						draw->AddTriangleFilled(ImVec2(at.x + along.x * s, at.y + along.y * s), ImVec2(at.x - along.x * s - along.y * s * 0.8f, at.y - along.y * s + along.x * s * 0.8f),
							ImVec2(at.x - along.x * s + along.y * s * 0.8f, at.y - along.y * s - along.x * s * 0.8f), fill);
					};
					triangle(size + 2.0f, casing);
					triangle(size, color);
				}
				passed += length;
			}
		}

		/** @brief Text on a dark plate, its left middle at a point. */
		void DrawLabel(ImDrawList *draw, const ImVec2 &at, const std::string &text, const ImU32 color)
		{
			const float dpi = ImGui::GetStyle().FontScaleDpi;
			const ImVec2 size = ImGui::CalcTextSize(text.c_str());
			const ImVec2 min(at.x, at.y - size.y * 0.5f - 2.0f * dpi);
			draw->AddRectFilled(min, ImVec2(min.x + size.x + 8.0f * dpi, min.y + size.y + 4.0f * dpi), EditorTheme::ToU32({ 0.05f, 0.05f, 0.05f, 0.80f }), 3.0f * dpi);
			draw->AddText(ImVec2(min.x + 4.0f * dpi, min.y + 2.0f * dpi), color, text.c_str());
		}

		/** @brief A pale band under the lines of the picked problem: they stand out and keep their colors. */
		void DrawPickedLines(ImDrawList *draw, const ViewportView &view, const float dpi)
		{
			const int selected = EditorTraffic::GetSelectedProblem();
			if (selected < 0)
				return;
			std::set<uint32_t> sources;
			for (const TrafficElement &element : EditorTraffic::GetProblems()[static_cast<size_t>(selected)].elements)
			{
				if (element.kind == TrafficElement::Kind::Edge)
					sources.insert(element.index);
			}
			for (const TrafficNetwork network : { TrafficNetwork::Aircraft, TrafficNetwork::GroundTrucks })
			{
				const std::vector<TaxiGraphEdge> &edges = EditorTraffic::GetGraph(network).GetEdges();
				const std::vector<EditorTraffic::GroundLine> &lines = EditorTraffic::GetGroundLines(network);
				for (size_t i = 0; i < lines.size() && !sources.empty(); ++i)
				{
					if (sources.contains(edges[i].source))
						DrawPieces(draw, ProjectLine(view, lines[i].points), EditorTheme::ToU32({ 1.0f, 1.0f, 1.0f, 0.60f }), 24.0f * dpi);
				}
			}
		}

		void DrawNetwork(ImDrawList *draw, const ViewportView &view, const EditorTraffic::Overlays &overlays, const float dpi)
		{
			const ImU32 casing = EditorTheme::ToU32(CASING);
			if (overlays.trucks)
			{
				const TaxiGraph &graph = EditorTraffic::GetGraph(TrafficNetwork::GroundTrucks);
				const std::vector<EditorTraffic::GroundLine> &lines = EditorTraffic::GetGroundLines(TrafficNetwork::GroundTrucks);
				const ImU32 color = EditorTheme::ToU32(GetTruckColor());
				for (size_t i = 0; i < lines.size(); ++i)
				{
					const std::vector<Piece> pieces = ProjectLine(view, lines[i].points);
					DrawPieces(draw, pieces, casing, 3.0f * dpi);
					DrawPieces(draw, pieces, color, 1.5f * dpi);
					if (graph.GetEdges()[i].oneWay)
						DrawArrows(draw, pieces, color, casing, 3.5f * dpi, ARROW_SPACING * dpi);
				}
			}

			const TaxiGraph &graph = EditorTraffic::GetGraph(TrafficNetwork::Aircraft);
			const std::vector<EditorTraffic::GroundLine> &lines = EditorTraffic::GetGroundLines(TrafficNetwork::Aircraft);
			if (!overlays.taxiLines && !overlays.zones)
				return;
			for (size_t i = 0; i < lines.size(); ++i)
			{
				const TaxiGraphEdge &edge = graph.GetEdges()[i];
				const std::vector<Piece> pieces = ProjectLine(view, lines[i].points);
				if (pieces.empty())
					continue;
				if (overlays.zones)
				{
					// Arrivals on one side of the line, departures on the other, ILS outside the arrivals
					bool kinds[3] = {};
					for (const TaxiZone &zone : edge.zones)
						kinds[static_cast<int>(zone.kind)] = true;
					const auto band = [&](const ActiveZoneKind kind, const float side)
					{
						if (kinds[static_cast<int>(kind)])
							DrawPieces(draw, pieces, EditorTheme::ToU32(GetZoneColor(kind)), 3.5f * dpi, side * dpi);
					};
					band(ActiveZoneKind::Arrival, -4.5f);
					band(ActiveZoneKind::Departure, 4.5f);
					band(ActiveZoneKind::Ils, -8.5f);
				}
				if (overlays.taxiLines)
				{
					// Runway lines take every size: white, thinner
					const ImU32 color = EditorTheme::ToU32(edge.runway ? ImVec4(1.0f, 1.0f, 1.0f, 0.9f) : GetWidthColor(edge.widthClass));
					DrawPieces(draw, pieces, casing, (edge.runway ? 3.0f : 4.5f) * dpi);
					DrawPieces(draw, pieces, color, (edge.runway ? 1.5f : 2.5f) * dpi);
					if (edge.oneWay)
						DrawArrows(draw, pieces, color, casing, 5.0f * dpi, ARROW_SPACING * dpi);
				}
			}
		}

		void DrawRoute(ImDrawList *draw, const ViewportView &view, const float dpi)
		{
			const TaxiRoute &route = EditorTraffic::GetRoute();
			if (!route.found || route.points.empty())
				return;
			const ImU32 color = EditorTheme::ToU32(ROUTE), casing = EditorTheme::ToU32(CASING);
			const std::vector<Piece> pieces = ProjectLine(view, EditorTraffic::GetRouteLine());
			DrawPieces(draw, pieces, casing, 9.0f * dpi);
			DrawPieces(draw, pieces, color, 6.0f * dpi);
			DrawArrows(draw, pieces, casing, color, 5.0f * dpi, ARROW_SPACING * dpi);

			const auto place = [&](const Point2 &point, ImVec2 &screen)
			{
				return view.WorldToScreen({ point.x, ViewportView::GroundHeight(point.x, point.z), point.z }, screen);
			};
			ImVec2 at;
			if (place(route.points.front(), at))
			{
				draw->AddCircleFilled(at, 7.0f * dpi, casing);
				draw->AddCircleFilled(at, 5.0f * dpi, color);
			}
			if (place(route.points.back(), at))
			{
				draw->AddCircleFilled(at, 8.0f * dpi, casing);
				draw->AddCircle(at, 6.0f * dpi, color, 0, 3.0f * dpi);
			}

			// Hold short: a bar across the route, and which runway for
			const std::vector<TaxiGraphRunway> &runways = EditorTraffic::GetGraph(TrafficNetwork::Aircraft).GetRunways();
			const std::vector<TaxiGraphEdge> &edges = EditorTraffic::GetGraph(TrafficNetwork::Aircraft).GetEdges();
			const std::vector<TaxiGraphNode> &nodes = EditorTraffic::GetGraph(TrafficNetwork::Aircraft).GetNodes();
			for (const TaxiHoldShort &hold : route.holds)
			{
				const TaxiRouteStep &step = route.steps[hold.step];
				const Point2 &next = nodes[step.forward ? edges[step.edge].to : edges[step.edge].from].position;
				ImVec2 ahead;
				if (!place(hold.position, at) || !place(next, ahead))
					continue;
				const float dx = ahead.x - at.x, dy = ahead.y - at.y;
				const float length = std::max(1e-3f, std::sqrt(dx * dx + dy * dy)), half = 13.0f * dpi;
				const ImVec2 a(at.x - dy / length * half, at.y + dx / length * half), b(at.x + dy / length * half, at.y - dx / length * half);
				draw->AddLine(a, b, IM_COL32_WHITE, 8.0f * dpi);
				draw->AddLine(a, b, EditorTheme::ToU32(GetZoneColor(ActiveZoneKind::Departure)), 5.0f * dpi);
				std::string names;
				for (const uint32_t runway : hold.runways)
					names += (names.empty() ? "" : ", ") + runways[runway].ends[0] + "/" + runways[runway].ends[1];
				// TRANSLATORS: Beside a taxi route in the viewport, where an aircraft waits before a runway: {} is the runway ("09/27")
				DrawLabel(draw, ImVec2(std::max(a.x, b.x) + 6.0f * dpi, at.y), TrF("Hold short {}", names), IM_COL32_WHITE);
			}
		}

		void DrawProblems(ImDrawList *draw, const ViewportView &view, const bool hovered, const float dpi)
		{
			const std::vector<TrafficProblem> &problems = EditorTraffic::GetProblems();
			const int selected = EditorTraffic::GetSelectedProblem();
			const float radius = MARKER_RADIUS * dpi;
			const ImVec2 mouse = ImGui::GetIO().MousePos;
			std::vector<const TrafficProblem *> under;

			const auto screen = [&](const Point2 &point, ImVec2 &at)
			{
				return view.WorldToScreen({ point.x, ViewportView::GroundHeight(point.x, point.z), point.z }, at) && view.Contains(at);
			};

			// Of markers on top of each other only one draws, an error's first
			std::set<std::pair<int, int>> taken;
			std::vector<std::pair<ImVec2, ImU32>> markers;
			for (const TrafficSeverity severity : { TrafficSeverity::Error, TrafficSeverity::Warning })
			{
				const ImU32 color = EditorTheme::ToU32(severity == TrafficSeverity::Error ? EditorTheme::Palette::Error : EditorTheme::Palette::Warning);
				for (const TrafficProblem &problem : problems)
				{
					if (problem.severity != severity)
						continue;
					for (const Point2 &point : problem.points)
					{
						ImVec2 at;
						if (!screen(point, at))
							continue;
						if (hovered && std::hypot(mouse.x - at.x, mouse.y - at.y) <= radius && (under.empty() || under.back() != &problem))
							under.push_back(&problem);
						if (!taken.emplace(static_cast<int>(at.x / radius), static_cast<int>(at.y / radius)).second)
							continue;
						markers.emplace_back(at, color);
					}
				}
			}
			for (auto marker = markers.rbegin(); marker != markers.rend(); ++marker)	// Errors last, over the warnings
			{
				const ImVec2 at = marker->first;
				const ImVec2 top(at.x, at.y - radius), left(at.x - radius, at.y + radius * 0.75f), right(at.x + radius, at.y + radius * 0.75f);
				draw->AddTriangleFilled(top, left, right, marker->second);
				draw->AddTriangle(top, left, right, EditorTheme::ToU32(CASING), 1.5f * dpi);
				draw->AddLine(ImVec2(at.x, at.y - radius * 0.35f), ImVec2(at.x, at.y + radius * 0.20f), IM_COL32_BLACK, 2.0f * dpi);
				draw->AddCircleFilled(ImVec2(at.x, at.y + radius * 0.50f), 1.2f * dpi, IM_COL32_BLACK);
			}
			if (selected >= 0)
			{
				for (const Point2 &point : problems[static_cast<size_t>(selected)].points)
				{
					if (ImVec2 at; screen(point, at))
						draw->AddCircle(at, radius * 1.9f, IM_COL32_WHITE, 0, 2.5f * dpi);
				}
			}
			if (!under.empty() && ImGui::BeginTooltip())
			{
				constexpr size_t MOST = 8;
				ImGui::PushTextWrapPos(420.0f * dpi);
				for (size_t i = 0; i < std::min(under.size(), MOST); ++i)
					ImGui::TextUnformatted(under[i]->message.c_str());
				if (under.size() > MOST)
				{
					const std::int64_t more = static_cast<std::int64_t>(under.size() - MOST);
					ImGui::TextUnformatted(TrNF("and {} more", "and {} more", more, more).c_str());
				}
				ImGui::PopTextWrapPos();
				ImGui::EndTooltip();
			}
		}

		/** @brief Fills a convex shape; its outline is under all of them. */
		void FillShape(ImDrawList *draw, std::vector<ImVec2> points, const ImU32 color)
		{
			float area = 0.0f;
			for (size_t i = 0; i < points.size(); ++i)
			{
				const ImVec2 &a = points[i], &b = points[(i + 1) % points.size()];
				area += a.x * b.y - b.x * a.y;
			}
			if (area < 0.0f)
				std::reverse(points.begin(), points.end());		// Seen from below: ImGui smooths the edges of clockwise ones
			draw->AddConvexPolyFilled(points.data(), static_cast<int>(points.size()), color);
		}

		/** @brief True when a place is in a convex shape, however it is wound. */
		bool IsInside(const std::vector<ImVec2> &points, const ImVec2 &place)
		{
			bool left = false, right = false;
			for (size_t i = 0; i < points.size(); ++i)
			{
				const ImVec2 &a = points[i], &b = points[(i + 1) % points.size()];
				const float side = (b.x - a.x) * (place.y - a.y) - (b.y - a.y) * (place.x - a.x);
				left = left || side < 0.0f;
				right = right || side > 0.0f;
			}
			return !(left && right);
		}

		/** @brief An aircraft from above on screen, as convex shapes: body, wings, tail. Empty when some of it is behind the camera. */
		std::vector<std::vector<ImVec2>> GetSilhouette(const ViewportView &view, const TrafficPlayer::Shown &aircraft, const double scale, const double raised = 0.0)
		{
			const AircraftShape shape = GetAircraftShape(aircraft.type);
			const double length = shape.length, body = length * 0.05, span = shape.wingspan * 0.5;
			// Meters to the right and back from the nose
			const std::vector<std::vector<Point2>> parts = {
				{ { 0.0, 0.0 }, { body, body * 2.5 }, { body, length * 0.80 }, { 0.0, length }, { -body, length * 0.80 }, { -body, body * 2.5 } },
				{ { 0.0, length * 0.34 }, { span, length * 0.58 }, { span, length * 0.64 }, { 0.0, length * 0.60 }, { -span, length * 0.64 }, { -span, length * 0.58 } },
				{ { 0.0, length * 0.84 }, { span * 0.36, length * 0.95 }, { span * 0.36, length }, { 0.0, length * 0.96 }, { -span * 0.36, length }, { -span * 0.36, length * 0.95 } },
			};
			const double heading = aircraft.heading * 0.017453292519943295, sine = std::sin(heading), cosine = std::cos(heading);
			std::vector<std::vector<ImVec2>> screen;
			for (const std::vector<Point2> &part : parts)
			{
				std::vector<ImVec2> &points = screen.emplace_back();
				for (const Point2 &point : part)
				{
					const double right = point.x * scale, ahead = (shape.nose - point.z) * scale;
					ImVec2 at;
					if (!view.WorldToScreen({ aircraft.position.x + sine * ahead + cosine * right, aircraft.position.y + raised, aircraft.position.z - cosine * ahead + sine * right }, at))
						return {};
					points.push_back(at);
				}
			}
			return screen;
		}

		/** @brief Ramp starts for airplanes in their airlines' colors, with their codes where there is room. */
		void DrawRampStarts(ImDrawList *draw, const ViewportView &view, const bool hovered, const float dpi)
		{
			constexpr float SMALLEST = 3.5f, LARGEST = 9.0f;	// Pixels
			constexpr double LABELED = 0.8;						// Pixels a meter at least
			const std::string &only = EditorTraffic::GetShownAirline();
			const ImU32 casing = EditorTheme::ToU32(CASING);
			const ImVec2 mouse = ImGui::GetIO().MousePos;
			const AirportDocument *document = EditorAirports::GetDocument();
			const EditorTraffic::RampMark *under = nullptr;
			std::vector<ImVec4> taken;		// Labels
			for (const EditorTraffic::RampMark &ramp : EditorTraffic::GetRampMarks())
			{
				ImVec2 at;
				if ((!only.empty() && std::ranges::find(ramp.airlines, only) == ramp.airlines.end()) || !view.WorldToScreen(ramp.position, at) || !view.Contains(at))
					continue;
				const double scale = view.PixelsPerMeter(ramp.position);
				const float radius = std::clamp(static_cast<float>(scale * 4.0), SMALLEST * dpi, LARGEST * dpi);
				draw->AddCircleFilled(at, radius + 1.5f * dpi, casing);
				// A slice for each airline
				const size_t slices = only.empty() ? ramp.airlines.size() : 1;
				if (slices <= 1)
					draw->AddCircleFilled(at, radius, EditorTheme::ToU32(GetAirlineColor(ramp.airlines.empty() ? std::string() : only.empty() ? ramp.airlines.front() : only)));
				for (size_t i = 0; i < slices && slices > 1; ++i)
				{
					const float turn = 6.2831853f / static_cast<float>(slices), start = turn * static_cast<float>(i) - 1.5707963f;
					draw->PathLineTo(at);
					draw->PathArcTo(at, radius, start, start + turn);
					draw->PathFillConvex(EditorTheme::ToU32(GetAirlineColor(ramp.airlines[i])));
				}
				if (hovered && std::hypot(mouse.x - at.x, mouse.y - at.y) <= radius + 2.0f * dpi)
					under = &ramp;
				if (ramp.label.empty() || scale < LABELED * dpi)
					continue;
				const ImVec2 size = ImGui::CalcTextSize(ramp.label.c_str());
				const ImVec2 place(at.x + radius + 4.0f * dpi, at.y);
				const ImVec4 box(place.x, place.y - size.y * 0.5f - 3.0f * dpi, place.x + size.x + 9.0f * dpi, place.y + size.y * 0.5f + 3.0f * dpi);
				if (std::ranges::any_of(taken, [&](const ImVec4 &other) { return box.x < other.z && other.x < box.z && box.y < other.w && other.y < box.w; }))
					continue;
				taken.push_back(box);
				DrawLabel(draw, place, ramp.label, IM_COL32_WHITE);
			}
			if (!under || !document || under->startup >= document->airport.startups.size())
				return;
			const AptStartup &startup = document->airport.startups[under->startup];
			if (!ImGui::BeginTooltip())
				return;
			ImGui::PushTextWrapPos(420.0f * dpi);
			ImGui::TextUnformatted((startup.name.empty() ? "#" + std::to_string(under->startup + 1) : startup.name).c_str());		// As the panel's lists
			std::string airlines;
			for (const std::string &airline : under->airlines)
				airlines += (airlines.empty() ? "" : " ") + CapitalizeAirline(airline);
			ImGui::TextUnformatted(airlines.empty() ? Tr("Takes any airline") : airlines.c_str());
			if (startup.hasMetadata)
				ImGui::TextDisabled("%s, %s", startup.widthCode.c_str(), startup.operationType.c_str());		// As apt.dat has them
			ImGui::PopTextWrapPos();
			ImGui::EndTooltip();
		}

		/** @brief The aircraft of the traffic run. */
		void DrawAircraft(ImDrawList *draw, const ViewportView &view, const bool hovered, const float dpi)
		{
			const ImU32 casing = EditorTheme::ToU32(CASING);
			const uint32_t selected = TrafficPlayer::GetSelected();
			const ImVec2 mouse = ImGui::GetIO().MousePos;

			for (const TrafficPlayer::Way &way : TrafficPlayer::GetWaysAhead())
			{
				// The others are the shown airline's
				const bool picked = way.aircraft == selected;
				const ImU32 color = EditorTheme::ToU32(picked ? ROUTE : GetAirlineColor(EditorTraffic::GetShownAirline()));
				const float width = picked ? 1.0f : 0.6f;
				const std::vector<Piece> pieces = ProjectLine(view, way.points);
				DrawPieces(draw, pieces, casing, 6.0f * width * dpi);
				DrawPieces(draw, pieces, color, 3.0f * width * dpi);
				DrawArrows(draw, pieces, color, casing, 5.0f * width * dpi, ARROW_SPACING * dpi);
				if (ImVec2 end; view.WorldToScreen(way.points.back(), end))
				{
					draw->AddCircleFilled(end, 7.0f * width * dpi, casing);
					draw->AddCircle(end, 5.0f * width * dpi, color, 0, 2.5f * width * dpi);
				}
			}

			struct Label
			{
				ImVec2 at;
				const TrafficPlayer::Shown *aircraft;
			};
			std::vector<Label> labels;
			for (const TrafficPlayer::Shown &aircraft : TrafficPlayer::GetAircraft())
			{
				ImVec2 at;
				double depth = 0.0;
				if (!view.WorldToScreen(aircraft.position, at, &depth))
					continue;
				const AircraftShape shape = GetAircraftShape(aircraft.type);
				const double pixels = shape.length * view.PixelsPerMeter(aircraft.position);
				if (at.x < view.imageMin.x - pixels || at.y < view.imageMin.y - pixels || at.x > view.imageMin.x + view.imageSize.x + pixels || at.y > view.imageMin.y + view.imageSize.y + pixels)
					continue;
				const double scale = std::max(1.0, SMALLEST_AIRCRAFT * dpi / std::max(pixels, 1e-6));
				const std::vector<std::vector<ImVec2>> silhouette = GetSilhouette(view, aircraft, scale);
				if (silhouette.empty())
					continue;
				if (hovered && std::ranges::any_of(silhouette, [&](const std::vector<ImVec2> &part) { return IsInside(part, mouse); }))
					s_HoveredAircraft = aircraft.id;

				const ImU32 color = EditorTheme::ToU32(GetAircraftColor(aircraft.phase, aircraft.departing, aircraft.airline));
				const double high = aircraft.position.y - aircraft.ground;
				if (ImVec2 below; high > 5.0 && view.WorldToScreen({ aircraft.position.x, aircraft.ground, aircraft.position.z }, below))
				{
					// What it is over
					draw->AddLine(at, below, casing, 1.5f * dpi);
					draw->AddCircleFilled(below, 2.5f * dpi, casing);
				}
				const bool picked = aircraft.id == selected;
				if (scale > 1.0 || !TrafficModels::IsDrawn(aircraft.id))
				{
					for (const std::vector<ImVec2> &part : silhouette)
						draw->AddPolyline(part.data(), static_cast<int>(part.size()), casing, ImDrawFlags_Closed, 3.0f * dpi);
					for (const std::vector<ImVec2> &part : silhouette)
						FillShape(draw, part, color);
				}
				else if (EditorTraffic::GetOverlays().airlines)
				{
					// Over its model, at the height of its body; seen from close up its livery, its label and its ramp start show whose it is
					const double strength = std::clamp((260.0 * dpi - pixels) / (170.0 * dpi), 0.0, 1.0);
					const ImU32 tint = (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(144.0 * strength) << IM_COL32_A_SHIFT);
					if (strength > 0.0)
					{
						for (const std::vector<ImVec2> &part : GetSilhouette(view, aircraft, scale, shape.length * 0.09))
							FillShape(draw, part, tint);
					}
				}
				if (picked)
				{
					const ImVec2 middle((silhouette[0][0].x + silhouette[0][3].x) * 0.5f, (silhouette[0][0].y + silhouette[0][3].y) * 0.5f);
					const float radius = static_cast<float>(std::max(pixels * scale, shape.wingspan / shape.length * pixels * scale) * 0.6);
					draw->AddCircle(middle, radius, casing, 0, 4.0f * dpi);
					draw->AddCircle(middle, radius, IM_COL32_WHITE, 0, 2.0f * dpi);
				}
				if (view.Contains(at) && (picked || aircraft.id == s_HoveredAircraft || (TrafficPlayer::GetOptions().labels && aircraft.phase != TrafficPhase::Parked)))
					labels.push_back({ ImVec2(at.x + 10.0f * dpi, at.y - 10.0f * dpi), &aircraft });
			}

			const TrafficSimulation &run = TrafficPlayer::GetPlayback().GetRun();
			for (const Label &label : labels)
			{
				const TrafficPlayer::Shown &aircraft = *label.aircraft;
				const ImU32 color = EditorTheme::ToU32(GetAircraftColor(aircraft.phase, aircraft.departing, aircraft.airline));
				const bool whole = aircraft.id == selected || aircraft.id == s_HoveredAircraft;
				DrawLabel(draw, label.at, whole ? TrafficPlayer::GetName(aircraft.id, aircraft.airline, aircraft.type) : TrafficPlayer::GetShortName(aircraft.id, aircraft.airline), color);
				const TrafficAircraft *found = whole ? run.Find(aircraft.id) : nullptr;
				if (!found)
					continue;
				const float line = ImGui::GetTextLineHeight() + 5.0f * dpi;
				const std::string doing = Tr(GetTrafficPhaseName(found->phase)) + (found->runway.empty() || found->phase == TrafficPhase::Parked ? std::string() : ", " + found->runway);
				DrawLabel(draw, ImVec2(label.at.x, label.at.y + line), doing, IM_COL32_WHITE);
				if (const std::string wait = TrafficPlayer::GetWaitText(*found); !wait.empty())
					DrawLabel(draw, ImVec2(label.at.x, label.at.y + line * 2.0f), wait, EditorTheme::ToU32(EditorTheme::Palette::Warning));
			}

			// Where aircraft got stuck
			for (const TrafficJam &jam : run.GetJams())
			{
				ImVec2 at;
				if (!view.WorldToScreen({ jam.position.x, ViewportView::GroundHeight(jam.position.x, jam.position.z), jam.position.z }, at) || !view.Contains(at))
					continue;
				const float size = 6.0f * dpi;
				for (const auto &[width, stroke] : { std::pair(6.0f * dpi, casing), std::pair(3.0f * dpi, EditorTheme::ToU32(EditorTheme::Palette::Error)) })
				{
					draw->AddLine(ImVec2(at.x - size, at.y - size), ImVec2(at.x + size, at.y + size), stroke, width);
					draw->AddLine(ImVec2(at.x - size, at.y + size), ImVec2(at.x + size, at.y - size), stroke, width);
				}
			}
		}
	}

	ImVec4 GetWidthColor(const int widthClass)
	{
		// Violet to pale yellow: apart from the zones' reds, the route's yellow and the trucks' brown
		static constexpr ImVec4 COLORS[WIDTH_CLASS_COUNT] = { { 0.70f, 0.52f, 1.00f, 1.0f }, { 0.36f, 0.58f, 1.00f, 1.0f }, { 0.18f, 0.80f, 0.95f, 1.0f },
			{ 0.20f, 0.85f, 0.52f, 1.0f }, { 0.68f, 0.90f, 0.25f, 1.0f }, { 0.96f, 0.96f, 0.78f, 1.0f } };
		return COLORS[std::clamp(widthClass, 0, WIDTH_CLASS_COUNT - 1)];
	}

	ImVec4 GetZoneColor(const ActiveZoneKind kind)
	{
		switch (kind)
		{
			case ActiveZoneKind::Arrival:	return { 1.0f, 0.48f, 0.20f, 1.0f };
			case ActiveZoneKind::Departure:	return { 0.93f, 0.16f, 0.18f, 1.0f };
			case ActiveZoneKind::Ils:		return { 0.92f, 0.32f, 0.88f, 1.0f };
		}
		return { 1.0f, 1.0f, 1.0f, 1.0f };
	}

	ImVec4 GetTruckColor()
	{
		return { 0.80f, 0.62f, 0.42f, 1.0f };
	}

	ImVec4 GetAirlineColor(const std::string &airline)
	{
		static constexpr ImVec4 COLORS[] = { { 0.30f, 0.56f, 1.00f, 1.0f }, { 1.00f, 0.62f, 0.15f, 1.0f }, { 0.28f, 0.80f, 0.36f, 1.0f }, { 0.96f, 0.32f, 0.32f, 1.0f },
			{ 0.70f, 0.50f, 1.00f, 1.0f }, { 0.20f, 0.86f, 0.92f, 1.0f }, { 0.98f, 0.90f, 0.28f, 1.0f }, { 1.00f, 0.56f, 0.82f, 1.0f }, { 0.74f, 0.96f, 0.36f, 1.0f },
			{ 0.78f, 0.55f, 0.34f, 1.0f }, { 0.12f, 0.64f, 0.58f, 1.0f }, { 0.86f, 0.86f, 1.00f, 1.0f },
			// Large airports have more than those: each as far from all before it as it gets
			{ 1.00f, 0.00f, 1.00f, 1.0f }, { 0.00f, 1.00f, 0.00f, 1.0f }, { 1.00f, 1.00f, 0.75f, 1.0f }, { 1.00f, 0.00f, 0.67f, 1.0f }, { 0.00f, 0.52f, 0.70f, 1.0f },
			{ 0.53f, 0.60f, 0.18f, 1.0f }, { 0.15f, 1.00f, 0.79f, 1.0f }, { 1.00f, 0.00f, 0.00f, 1.0f }, { 0.70f, 0.42f, 0.47f, 1.0f }, { 0.53f, 0.30f, 1.00f, 1.0f },
			{ 0.54f, 0.42f, 0.70f, 1.0f }, { 0.60f, 0.70f, 0.52f, 1.0f }, { 0.80f, 0.24f, 0.80f, 1.0f }, { 0.80f, 0.24f, 0.47f, 1.0f }, { 0.80f, 0.33f, 0.00f, 1.0f },
			{ 0.75f, 1.00f, 0.92f, 1.0f }, { 1.00f, 0.00f, 0.42f, 1.0f }, { 0.00f, 0.60f, 0.35f, 1.0f }, { 0.00f, 1.00f, 0.42f, 1.0f }, { 1.00f, 0.75f, 0.75f, 1.0f } };
		if (airline.empty())
			return { 0.72f, 0.74f, 0.78f, 1.0f };
		const size_t number = EditorTraffic::GetAirlineNumber(airline);
		if (number < std::size(COLORS))
			return COLORS[number];
		// The largest have more still: hues as far apart as they get, paler and brighter by turns
		const float hue = std::fmod(static_cast<float>(number) * 0.61803399f, 1.0f);
		ImVec4 color(0.0f, 0.0f, 0.0f, 1.0f);
		ImGui::ColorConvertHSVtoRGB(hue, number % 2 == 0 ? 0.45f : 0.75f, number % 3 == 0 ? 0.75f : 0.95f, color.x, color.y, color.z);
		return color;
	}

	ImVec4 GetAircraftColor(const TrafficPhase phase, const bool departing, const std::string &airline)
	{
		if (EditorTraffic::GetOverlays().airlines)
			return GetAirlineColor(airline);
		if (phase == TrafficPhase::Parked)
			return { 0.72f, 0.74f, 0.78f, 1.0f };
		return departing ? ImVec4(0.55f, 0.95f, 0.45f, 1.0f) : ImVec4(0.45f, 0.82f, 1.0f, 1.0f);
	}

	uint32_t GetHoveredAircraft()
	{
		return s_HoveredAircraft;
	}

	void Draw(const ViewportView &view, const bool hovered)
	{
		s_HoveredAircraft = 0;
		const EditorTraffic::Overlays &overlays = EditorTraffic::GetOverlays();
		if ((!overlays.show && !overlays.airlines && !TrafficPlayer::HasRun()) || !view.valid)
			return;
		SEDX_PERF_SCOPE("Main: traffic overlay");
		EditorTraffic::Update();
		const float dpi = ImGui::GetStyle().FontScaleDpi;
		ImDrawList *draw = ImGui::GetWindowDrawList();
		draw->PushClipRect(view.imageMin, ImVec2(view.imageMin.x + view.imageSize.x, view.imageMin.y + view.imageSize.y), true);
		if (overlays.show)
		{
			if (overlays.problems)
				DrawPickedLines(draw, view, dpi);
			DrawNetwork(draw, view, overlays, dpi);
			DrawRoute(draw, view, dpi);
		}
		if (overlays.airlines)
			DrawRampStarts(draw, view, hovered, dpi);
		if (TrafficPlayer::HasRun())
			DrawAircraft(draw, view, hovered, dpi);
		if (overlays.show && overlays.problems)
			DrawProblems(draw, view, hovered && s_HoveredAircraft == 0, dpi);
		draw->PopClipRect();
	}
}

// -------------------------------------------------------
