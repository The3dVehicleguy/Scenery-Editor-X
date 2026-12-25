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
 * traffic_panel.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "traffic_panel.h"
#include <Editor/core/editor_airports.h>
#include <Editor/core/editor_selection.h>
#include <Editor/core/editor_theme.h>
#include <Editor/core/editor_traffic.h>
#include <Editor/core/editor_ui.h>
#include <Editor/core/traffic_overlay.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include <SceneryEditorX/i18n/tr.h>
#include <SceneryEditorX/renderer/font/font_awesome.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	using namespace XPlane;

	namespace
	{
		constexpr float WIDE = 760.0f;			// Two columns from this width on (before DPI scaling)
		constexpr float LABEL_WIDTH = 110.0f;

		/** @brief "1,870 ft (570 m)", miles from one on. */
		std::string Distance(const double meters)
		{
			const double feet = meters / 0.3048;
			return feet < 5280.0 ? TrF("{:.0f} ft ({:.0f} m)", feet, meters) : TrF("{:.1f} mi ({:.1f} km)", feet / 5280.0, meters / 1000.0);
		}

		std::string RampName(const AptAirport &airport, const int index)
		{
			const std::string &name = airport.startups[static_cast<size_t>(index)].name;
			return name.empty() ? "#" + std::to_string(index + 1) : name;
		}

		std::string SizeName(const int widthClass)
		{
			// TRANSLATORS: An aircraft size (ICAO code letter) and the widest wings it allows
			return TrF("{} (wingspan up to {:.0f} ft)", GetWidthClassLetter(widthClass), GetWidthClassWingspan(widthClass) / 0.3048);
		}

		std::string Join(const std::vector<std::string> &names)
		{
			std::string text;
			for (const std::string &name : names)
				text += (text.empty() ? "" : ", ") + name;
			return text;
		}

		/** @brief Letters or words in their overlay colors after a checkbox: its legend. */
		void Legend(const ImVec4 &color, const char *text)
		{
			ImGui::SameLine(0.0f, 5.0f * ImGui::GetStyle().FontScaleDpi);
			ImGui::AlignTextToFramePadding();
			ImGui::TextColored(EditorTheme::ToStyle(color), "%s", text);
		}
	}

	TrafficPanel::TrafficPanel(EditorContext *context) : m_Context(context)
	{
		m_Title = "TRAFFIC";
	}

	void TrafficPanel::OnUIRender(bool &isOpen)
	{
		if (EditorUI::BeginPanel("TRAFFIC###Traffic", &isOpen))
		{
			EditorTraffic::Update();
			const AirportDocument *document = EditorAirports::GetDocument();
			if (!document)
				EditorUI::EmptyState("Open an airport to check its taxi routes, ramp starts, truck routes and traffic flows");
			else
			{
				DrawOverlayOptions();
				const bool wide = ImGui::GetContentRegionAvail().x >= WIDE * ImGui::GetStyle().FontScaleDpi;
				if (wide != m_Wide)
					m_ShownProblem = -1;	// The other layout's headings open and close by themselves
				m_Wide = wide;
				// Measured outside the table: in one, what is available goes past the panel's end
				const float height = std::max(80.0f * ImGui::GetStyle().FontScaleDpi, ImGui::GetContentRegionAvail().y - 2.0f * ImGui::GetStyle().CellPadding.y - 1.0f);
				if (wide && ImGui::BeginTable("##TrafficColumns", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
				{
					// A window per column: they scroll by themselves, and a list clipper straight in a table takes its items for table rows
					ImGui::TableSetupColumn("##Problems", ImGuiTableColumnFlags_WidthStretch, 1.4f);
					ImGui::TableSetupColumn("##Tests", ImGuiTableColumnFlags_WidthStretch, 1.0f);
					ImGui::TableNextRow();
					ImGui::TableNextColumn();
					if (ImGui::BeginChild("##ProblemsColumn", ImVec2(0.0f, height)))
						DrawProblems();
					ImGui::EndChild();
					ImGui::TableNextColumn();
					if (ImGui::BeginChild("##TestsColumn", ImVec2(0.0f, height)))
					{
						DrawRouteTest();
						DrawFlow();
					}
					ImGui::EndChild();
					ImGui::EndTable();
				}
				else if (!wide)
				{
					DrawProblems();
					DrawRouteTest();
					DrawFlow();
				}
			}
		}
		EditorUI::EndPanel();
	}

	void TrafficPanel::DrawOverlayOptions()
	{
		EditorTraffic::Overlays &overlays = EditorTraffic::GetOverlays();
		// A switch and its legend stay together: the next ones go on a new line when they don't fit
		const auto option = [this](const size_t index, const auto &draw)
		{
			if (index > 0)
			{
				ImGui::SameLine(0.0f, 16.0f * ImGui::GetStyle().FontScaleDpi);
				if (ImGui::GetContentRegionAvail().x < m_OptionWidths[index])
					ImGui::NewLine();
			}
			ImGui::BeginGroup();
			draw();
			ImGui::EndGroup();
			m_OptionWidths[index] = ImGui::GetItemRectSize().x;
		};
		option(0, [&]
		{
			ImGui::Checkbox(TrL("Show in viewport"), &overlays.show);
			EditorUI::ItemTooltip("Draw the airport's traffic setup over the viewport");
		});
		ImGui::BeginDisabled(!overlays.show);
		option(1, [&]
		{
			ImGui::Checkbox(TrL("Taxi lines"), &overlays.taxiLines);
			EditorUI::ItemTooltip("Colored by the largest aircraft each line takes; arrows point along one-way lines, and runway lines are white");
			for (int size = 0; size < WIDTH_CLASS_COUNT; ++size)
				Legend(TrafficOverlay::GetWidthColor(size), std::string(1, GetWidthClassLetter(size)).c_str());
		});
		option(2, [&]
		{
			ImGui::Checkbox(TrL("Active zones"), &overlays.zones);
			EditorUI::ItemTooltip("Beside the taxi lines: where aircraft need a clearance because a runway is in use for arrivals or departures, or its ILS is");
			Legend(TrafficOverlay::GetZoneColor(ActiveZoneKind::Arrival), Tr("Arrivals"));
			Legend(TrafficOverlay::GetZoneColor(ActiveZoneKind::Departure), Tr("Departures"));
			Legend(TrafficOverlay::GetZoneColor(ActiveZoneKind::Ils), "ILS");
		});
		option(3, [&]
		{
			ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::ToStyle(TrafficOverlay::GetTruckColor()));
			ImGui::Checkbox(TrL("Truck routes"), &overlays.trucks);
			ImGui::PopStyleColor();
		});
		option(4, [&]
		{
			ImGui::Checkbox(TrL("Problems##Overlay"), &overlays.problems);
		});
		ImGui::EndDisabled();
	}

	void TrafficPanel::DrawProblems()
	{
		if (!EditorUI::SectionHeader("PROBLEMS"))
			return;
		const std::vector<TrafficProblem> &problems = EditorTraffic::GetProblems();
		if (EditorTraffic::GetGraph(TrafficNetwork::Aircraft).IsEmpty())
			ImGui::TextWrapped("%s", Tr("This airport has no taxi routes: X-Plane makes simple ones up from the runways and ramp starts."));
		if (problems.empty())
		{
			EditorUI::EmptyState("No problems found");
			return;
		}

		const std::int64_t errors = std::count_if(problems.begin(), problems.end(), [](const TrafficProblem &problem) { return problem.severity == TrafficSeverity::Error; });
		const std::int64_t warnings = static_cast<std::int64_t>(problems.size()) - errors;
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(TrNF("{} error", "{} errors", errors, errors).c_str());
		ImGui::SameLine();
		ImGui::Checkbox((TrNF("{} warning", "{} warnings", warnings, warnings) + "###Warnings").c_str(), &m_Warnings);
		ImGui::SameLine();
		EditorUI::SearchFilter("##ProblemFilter", m_ProblemFilter);

		// One heading per check, errors' checks first
		const int selected = EditorTraffic::GetSelectedProblem();
		const bool reveal = selected >= 0 && selected != m_ShownProblem;	// Picked elsewhere: its heading opens, the list scrolls to it
		m_ShownProblem = selected;
		int picked = -1;
		for (const TrafficSeverity severity : { TrafficSeverity::Error, TrafficSeverity::Warning })
		{
			if (severity == TrafficSeverity::Warning && !m_Warnings)
				continue;
			for (size_t first = 0; first < problems.size();)
			{
				size_t last = first;
				std::vector<size_t> rows;
				for (; last < problems.size() && problems[last].check == problems[first].check; ++last)
				{
					if (problems[last].severity == severity && m_ProblemFilter.PassFilter(problems[last].message.c_str()))
						rows.push_back(last);
				}
				const TrafficCheck check = problems[first].check;
				first = last;
				if (rows.empty())
					continue;
				const ImVec4 color = EditorTheme::ToStyle(severity == TrafficSeverity::Error ? EditorTheme::Palette::Error : EditorTheme::Palette::Warning);
				const auto shown = reveal ? std::ranges::find(rows, static_cast<size_t>(selected)) : rows.end();
				if (shown != rows.end())
					ImGui::SetNextItemOpen(true);
				ImGui::PushStyleColor(ImGuiCol_Text, color);
				const std::string label = std::string(severity == TrafficSeverity::Error ? SEDX_ICON_TIMES_CIRCLE : SEDX_ICON_EXCLAMATION_TRIANGLE) + "  " + Tr(GetTrafficCheckName(check)) +
					" (" + std::to_string(rows.size()) + ")###Check" + std::to_string(static_cast<int>(check)) + (severity == TrafficSeverity::Error ? "e" : "w");
				const bool open = ImGui::TreeNodeEx(label.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth | (severity == TrafficSeverity::Error ? ImGuiTreeNodeFlags_DefaultOpen : 0));
				ImGui::PopStyleColor();
				if (!open)
					continue;
				ImGuiListClipper clipper;
				clipper.Begin(static_cast<int>(rows.size()));
				if (shown != rows.end())
					clipper.IncludeItemByIndex(static_cast<int>(shown - rows.begin()));
				while (clipper.Step())
				{
					for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
					{
						const int index = static_cast<int>(rows[static_cast<size_t>(i)]);
						const TrafficProblem &problem = problems[static_cast<size_t>(index)];
						ImGui::PushID(index);
						const bool cut = ImGui::CalcTextSize(problem.message.c_str()).x > ImGui::GetContentRegionAvail().x;
						if (ImGui::Selectable(problem.message.c_str(), index == selected))
							picked = index;
						if (reveal && index == selected)
							ImGui::SetScrollHereY();
						if (cut && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
							ImGui::SetTooltip("%s", problem.message.c_str());
						else if (!cut && !problem.points.empty())
							EditorUI::ItemTooltip("Click to see it in the viewport; F frames it again");
						ImGui::PopID();
					}
				}
				ImGui::TreePop();
			}
		}
		if (picked >= 0)
		{
			EditorTraffic::SelectProblem(m_Context, picked);
			m_ShownProblem = picked;	// Already in view
		}
	}

	void TrafficPanel::DrawRouteTest()
	{
		if (!EditorUI::SectionHeader("TAXI ROUTE TEST"))
			return;
		const AptAirport &airport = EditorAirports::GetDocument()->airport;
		const TaxiGraph &graph = EditorTraffic::GetGraph(TrafficNetwork::Aircraft);
		if (graph.IsEmpty() || airport.startups.empty())
		{
			EditorUI::EmptyState("Needs taxi routes and a ramp start");
			return;
		}
		EditorTraffic::RouteTest test = EditorTraffic::GetRouteTest();
		if (test.rampStart >= static_cast<int>(airport.startups.size()))
			test.rampStart = -1;
		bool changed = false;
		if (EditorUI::BeginPropertyGrid("##RouteTest", LABEL_WIDTH))
		{
			EditorUI::PropertyLabel("Direction");
			if (ImGui::RadioButton(TrL("Departure"), test.departure))
				changed = test.departure = true;
			ImGui::SameLine();
			if (ImGui::RadioButton(TrL("Arrival"), !test.departure))
			{
				test.departure = false;
				changed = true;
			}

			EditorUI::PropertyLabel("Ramp start");
			const XPlane::AirportElementComponent *element = EditorAirports::GetSelectedElement(m_Context);
			const bool canTake = element && element->kind == AirportElementKind::Startup && element->index < airport.startups.size() && static_cast<int>(element->index) != test.rampStart;
			const float button = ImGui::GetFrameHeight();
			ImGui::SetNextItemWidth(-button - ImGui::GetStyle().ItemSpacing.x);
			if (ImGui::BeginCombo("##RampStart", test.rampStart >= 0 ? RampName(airport, test.rampStart).c_str() : Tr("Choose..."), ImGuiComboFlags_HeightLarge))
			{
				if (ImGui::IsWindowAppearing())
				{
					m_RampFilter.Clear();
					ImGui::SetKeyboardFocusHere();
				}
				EditorUI::SearchFilter("##RampFilter", m_RampFilter);
				for (int i = 0; i < static_cast<int>(airport.startups.size()); ++i)
				{
					const std::string name = RampName(airport, i);
					if (!m_RampFilter.PassFilter(name.c_str()))
						continue;
					ImGui::PushID(i);
					if (ImGui::Selectable(name.c_str(), i == test.rampStart))
					{
						test.rampStart = i;
						changed = true;
					}
					ImGui::PopID();
				}
				ImGui::EndCombo();
			}
			ImGui::SameLine();
			ImGui::BeginDisabled(!canTake);
			if (ImGui::Button((std::string(SEDX_ICON_CROSSHAIRS) + "##TakeRamp").c_str(), ImVec2(button, button)))
			{
				test.rampStart = static_cast<int>(element->index);
				changed = true;
			}
			ImGui::EndDisabled();
			EditorUI::ItemTooltip("Take the ramp start selected in the viewport");

			EditorUI::PropertyLabel("Runway");
			const int flow = EditorTraffic::GetFlow();
			if (ImGui::BeginCombo("##Runway", test.runway.empty() ? Tr("Choose...") : test.runway.c_str()))
			{
				for (uint32_t r = 0; r < graph.GetRunways().size(); ++r)
				{
					if (graph.GetRunwayNodes(r).empty())
						continue;
					for (const std::string &end : graph.GetRunways()[r].ends)
					{
						const bool used = flow != NO_TRAFFIC_FLOW && std::ranges::any_of(airport.flows[static_cast<size_t>(flow)].runwayUses, [&](const AptRunwayUse &use)
						{
							return use.runway == end && (test.departure ? use.departures : use.arrivals);
						});
						// TRANSLATORS: A runway the traffic flow below uses: "27, in use"
						if (ImGui::Selectable(((used ? TrF("{}, in use", end) : end) + "###" + end).c_str(), end == test.runway))
						{
							test.runway = end;
							changed = true;
						}
					}
				}
				ImGui::EndCombo();
			}

			EditorUI::PropertyLabel("Aircraft size");
			const std::string rampSize = test.widthClass < 0 && test.rampStart >= 0 ? TrF("The ramp start's: {}", GetWidthClassLetter(EditorTraffic::GetRouteWidthClass())) :
				std::string(Tr("The ramp start's"));
			if (ImGui::BeginCombo("##Size", test.widthClass < 0 ? rampSize.c_str() : SizeName(test.widthClass).c_str()))
			{
				if (ImGui::Selectable(TrL("The ramp start's"), test.widthClass < 0))
				{
					test.widthClass = -1;
					changed = true;
				}
				for (int size = 0; size < WIDTH_CLASS_COUNT; ++size)
				{
					if (ImGui::Selectable(SizeName(size).c_str(), size == test.widthClass))
					{
						test.widthClass = size;
						changed = true;
					}
				}
				ImGui::EndCombo();
			}
			if (changed)
			{
				EditorTraffic::SetRouteTest(test);
				if (EditorTraffic::GetRoute().found)
					EditorTraffic::GetOverlays().show = true;
			}

			const TaxiRoute &route = EditorTraffic::GetRoute();
			if (test.rampStart >= 0 && !test.runway.empty())
			{
				EditorUI::PropertyLabel("Route");
				if (route.found)
				{
					ImGui::TextUnformatted(Distance(route.length).c_str());
					ImGui::SameLine();
					if (ImGui::SmallButton(TrL("Show")))
						EditorTraffic::FrameRoute();
					EditorUI::PropertyLabel("Along");
					ImGui::TextWrapped("%s", route.names.empty() ? Tr("Unnamed taxi lines") : Join(route.names).c_str());
					EditorUI::PropertyLabel("Holds short of");
					std::vector<std::string> holds;
					for (const TaxiHoldShort &hold : route.holds)
					{
						for (const uint32_t runway : hold.runways)
							holds.push_back(graph.GetRunways()[runway].ends[0] + "/" + graph.GetRunways()[runway].ends[1]);
					}
					ImGui::TextWrapped("%s", holds.empty() ? "-" : Join(holds).c_str());
				}
				else
				{
					const std::string size(1, GetWidthClassLetter(EditorTraffic::GetRouteWidthClass()));
					std::string text = TrF("None for size {} aircraft", size);
					if (const int widest = EditorTraffic::GetWidestRouteClass(); widest >= 0)
						text += ". " + TrF("Size {} gets there", GetWidthClassLetter(widest));
					ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::ToStyle(EditorTheme::Palette::Error));
					ImGui::TextWrapped("%s", text.c_str());
					ImGui::PopStyleColor();
				}
			}
			EditorUI::EndPropertyGrid();
		}
	}

	void TrafficPanel::DrawFlow()
	{
		if (!EditorUI::SectionHeader("TRAFFIC FLOW"))
			return;
		const AptAirport &airport = EditorAirports::GetDocument()->airport;
		if (airport.flows.empty())
		{
			EditorUI::EmptyState("This airport has no traffic flows: X-Plane makes its own");
			return;
		}
		TrafficWeather &weather = EditorTraffic::GetWeather();
		if (!EditorUI::BeginPropertyGrid("##Flow", LABEL_WIDTH))
			return;
		EditorUI::PropertyLabel("Wind from");
		ImGui::SliderInt("##WindDirection", &weather.windDirection, 0, 359, "%03d deg", ImGuiSliderFlags_AlwaysClamp);
		EditorUI::ItemTooltip("Magnetic, as the flows' rules are");
		EditorUI::PropertyLabel("Wind speed");
		ImGui::SliderInt("##WindSpeed", &weather.windSpeedKnots, 0, 60, "%d kt", ImGuiSliderFlags_AlwaysClamp);
		EditorUI::PropertyLabel("Ceiling");
		ImGui::SliderInt("##Ceiling", &weather.ceilingFt, 0, 10000, "%d ft", ImGuiSliderFlags_AlwaysClamp);
		EditorUI::PropertyLabel("Visibility");
		ImGui::SliderFloat("##Visibility", &weather.visibilitySm, 0.0f, 20.0f, "%.1f sm", ImGuiSliderFlags_AlwaysClamp);
		EditorUI::PropertyLabel("Time (UTC)");
		int minutes = weather.timeUtc / 100 * 60 + weather.timeUtc % 100;
		char time[16];
		std::snprintf(time, sizeof(time), "%02d:%02d", minutes / 60, minutes % 60);
		if (ImGui::SliderInt("##Time", &minutes, 0, 24 * 60 - 1, time, ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput))
			weather.timeUtc = minutes / 60 * 100 + minutes % 60;

		EditorUI::PropertyLabel("Flow in use");
		const int index = EditorTraffic::GetFlow();
		if (index == NO_TRAFFIC_FLOW)
		{
			ImGui::TextColored(EditorTheme::ToStyle(EditorTheme::Palette::Warning), "%s", Tr("None takes this weather"));
			EditorUI::EndPropertyGrid();
			return;
		}
		const AptFlow &flow = airport.flows[static_cast<size_t>(index)];
		ImGui::TextWrapped("%s", flow.name.empty() ? ("#" + std::to_string(index + 1)).c_str() : flow.name.c_str());
		for (const bool departures : { false, true })
		{
			std::vector<std::string> runways;
			for (const AptRunwayUse &use : flow.runwayUses)
			{
				if ((departures ? use.departures : use.arrivals) && std::ranges::find(runways, use.runway) == runways.end())
					runways.push_back(use.runway);
			}
			EditorUI::PropertyLabel(departures ? Text("Departures") : Text("Arrivals"));
			ImGui::TextWrapped("%s", runways.empty() ? "-" : Join(runways).c_str());
		}
		EditorUI::EndPropertyGrid();
	}
}

// -------------------------------------------------------
