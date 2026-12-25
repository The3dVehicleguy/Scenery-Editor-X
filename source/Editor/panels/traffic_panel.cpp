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
#include <Editor/core/traffic_player.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <optional>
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

		/** @brief "00:12:30". */
		std::string Clock(const double seconds)
		{
			const int whole = static_cast<int>(seconds);
			char text[16];
			std::snprintf(text, sizeof(text), "%02d:%02d:%02d", whole / 3600 % 100, whole / 60 % 60, whole % 60);
			return text;
		}

		std::string FlowName(const AptAirport &airport, const int index)
		{
			const std::string &name = airport.flows[static_cast<size_t>(index)].name;
			return name.empty() ? "#" + std::to_string(index + 1) : name;
		}

		std::string RampName(const AptAirport &airport, const int index)
		{
			const std::string &name = airport.startups[static_cast<size_t>(index)].name;
			return name.empty() ? "#" + std::to_string(index + 1) : name;
		}

		/** @brief "Jet C". */
		std::string TypeName(const AircraftType &type)
		{
			// TRANSLATORS: A type of aircraft: its kind ("Jet") and its size letter
			return TrF("{} {}", Tr(GetAircraftKindName(type.kind)), GetWidthClassLetter(type.widthClass));
		}

		/** @brief "12:30", minutes and seconds. */
		std::string Minutes(const uint64_t steps)
		{
			const uint64_t seconds = steps / TrafficSimulation::STEPS_PER_SECOND;
			char text[24];
			std::snprintf(text, sizeof(text), "%u:%02u", static_cast<unsigned int>(seconds / 60), static_cast<unsigned int>(seconds % 60));
			return text;
		}

		/** @brief Goes to a time and place of the run. */
		void GoTo(const uint64_t step, const Point2 &place)
		{
			TrafficPlayer::Pause();
			TrafficPlayer::SeekTo(static_cast<double>(step) / TrafficSimulation::STEPS_PER_SECOND);
			TrafficPlayer::Frame(place);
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
				const bool wide = ImGui::GetContentRegionAvail().x >= WIDE * ImGui::GetStyle().FontScaleDpi;
				if (wide != m_Wide)
				{
					m_ShownProblem = -1;	// The other layout's headings open and close by themselves
					m_ShownAircraft = 0;
				}
				m_Wide = wide;
				if (ImGui::BeginTabBar("##TrafficTabs"))
				{
					if (ImGui::BeginTabItem(TrL("Setup")))
					{
						EditorUI::UnderlineTab();
						DrawSetup();
						ImGui::EndTabItem();
					}
					const bool airlines = EditorTraffic::TakeStartupAirlines();
					m_KeepAirlines = m_KeepAirlines || airlines;
					const bool started = TrafficPlayer::HasRun() && !m_HadRun;
					const bool open = started && !m_KeepAirlines;
					m_HadRun = TrafficPlayer::HasRun();
					if (started)
						m_KeepAirlines = false;
					if (ImGui::BeginTabItem(TrL("Simulation"), nullptr, open ? ImGuiTabItemFlags_SetSelected : 0))
					{
						EditorUI::UnderlineTab();
						DrawSimulation();
						ImGui::EndTabItem();
					}
					if (ImGui::BeginTabItem(TrL("Airlines"), nullptr, airlines ? ImGuiTabItemFlags_SetSelected : 0))
					{
						EditorUI::UnderlineTab();
						DrawAirlines();
						ImGui::EndTabItem();
					}
					ImGui::EndTabBar();
				}
			}
		}
		EditorUI::EndPanel();
	}

	template<typename Left, typename Right>
	void TrafficPanel::DrawColumns(const char *id, const float leftShare, const Left &left, const Right &right)
	{
		if (!m_Wide)
		{
			left();
			right();
			return;
		}
		// Measured outside the table: in one, what is available goes past the panel's end
		const float height = std::max(80.0f * ImGui::GetStyle().FontScaleDpi, ImGui::GetContentRegionAvail().y - 2.0f * ImGui::GetStyle().CellPadding.y - 1.0f);
		if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
			return;
		// A window per column: they scroll by themselves, and a list clipper straight in a table takes its items for table rows
		ImGui::TableSetupColumn("##Left", ImGuiTableColumnFlags_WidthStretch, leftShare);
		ImGui::TableSetupColumn("##Right", ImGuiTableColumnFlags_WidthStretch, 1.0f);
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		if (ImGui::BeginChild("##LeftColumn", ImVec2(0.0f, height)))
			left();
		ImGui::EndChild();
		ImGui::TableNextColumn();
		if (ImGui::BeginChild("##RightColumn", ImVec2(0.0f, height)))
			right();
		ImGui::EndChild();
		ImGui::EndTable();
	}

	void TrafficPanel::DrawSetup()
	{
		DrawOverlayOptions();
		DrawColumns("##TrafficColumns", 1.4f, [this] { DrawProblems(); }, [this]
		{
			DrawRouteTest();
			DrawFlow(false);
		});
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
			TrafficPlayer::Select(0);	// F frames the problem now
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

	void TrafficPanel::DrawFlow(const bool simulation)
	{
		if (!EditorUI::SectionHeader("TRAFFIC FLOW"))
			return;
		const AptAirport &airport = EditorAirports::GetDocument()->airport;
		TrafficWeather &weather = EditorTraffic::GetWeather();
		if (!EditorUI::BeginPropertyGrid("##Flow", LABEL_WIDTH))
			return;
		TrafficScenario &scenario = TrafficPlayer::GetScenario();
		const bool forced = simulation && scenario.flow >= 0 && scenario.flow < static_cast<int>(airport.flows.size());
		const int index = forced ? scenario.flow : EditorTraffic::GetFlow();
		if (simulation && !airport.flows.empty())
		{
			EditorUI::PropertyLabel("Flow");
			if (ImGui::BeginCombo("##ForcedFlow", forced ? FlowName(airport, scenario.flow).c_str() : Tr("The weather's")))
			{
				if (ImGui::Selectable(TrL("The weather's"), !forced))
					scenario.flow = AUTOMATIC_FLOW;
				for (int i = 0; i < static_cast<int>(airport.flows.size()); ++i)
				{
					if (ImGui::Selectable((FlowName(airport, i) + "###Flow" + std::to_string(i)).c_str(), forced && i == scenario.flow))
						scenario.flow = i;
				}
				ImGui::EndCombo();
			}
		}
		EditorUI::PropertyLabel("Wind from");
		ImGui::SliderInt("##WindDirection", &weather.windDirection, 0, 359, "%03d deg", ImGuiSliderFlags_AlwaysClamp);
		EditorUI::ItemTooltip("Magnetic, as the flows' rules are");
		EditorUI::PropertyLabel("Wind speed");
		ImGui::SliderInt("##WindSpeed", &weather.windSpeedKnots, 0, 60, "%d kt", ImGuiSliderFlags_AlwaysClamp);
		if (!airport.flows.empty())
		{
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
		}

		EditorUI::PropertyLabel("Flow in use");
		if (index == NO_TRAFFIC_FLOW)
		{
			if (airport.flows.empty())
				ImGui::TextWrapped("%s", simulation ? Tr("This airport has no traffic flows: the wind picks the runways (an estimate)") : Tr("This airport has no traffic flows: X-Plane makes its own"));
			else
				ImGui::TextColored(EditorTheme::ToStyle(EditorTheme::Palette::Warning), "%s", Tr("None takes this weather"));
			EditorUI::EndPropertyGrid();
			return;
		}
		ImGui::TextWrapped("%s", FlowName(airport, index).c_str());
		for (const bool departures : { false, true })
		{
			std::vector<std::string> runways;
			for (const AptRunwayUse &use : airport.flows[static_cast<size_t>(index)].runwayUses)
			{
				if ((departures ? use.departures : use.arrivals) && std::ranges::find(runways, use.runway) == runways.end())
					runways.push_back(use.runway);
			}
			EditorUI::PropertyLabel(departures ? Text("Departures") : Text("Arrivals"));
			ImGui::TextWrapped("%s", runways.empty() ? "-" : Join(runways).c_str());
		}
		EditorUI::EndPropertyGrid();
	}

	// -------------------------------------------------------

	void TrafficPanel::DrawSimulation()
	{
		const AptAirport &airport = EditorAirports::GetDocument()->airport;
		if (EditorTraffic::GetGraph(TrafficNetwork::Aircraft).IsEmpty() || airport.startups.empty())
		{
			EditorUI::EmptyState("Needs taxi routes and a ramp start");
			return;
		}
		DrawTimeline();
		DrawColumns("##SimulationColumns", 1.6f, [this] { DrawAircraft(); }, [this]
		{
			DrawScenario();
			DrawFlow(true);
			DrawJams();
		});
	}

	void TrafficPanel::DrawTimeline()
	{
		const float dpi = ImGui::GetStyle().FontScaleDpi;
		const TrafficPlayback &playback = TrafficPlayer::GetPlayback();
		const bool playing = playback.IsPlaying();
		const auto button = [](const char *icon, const char *label, const char *id)
		{
			return ImGui::Button((std::string(icon) + "  " + label + "###" + id).c_str());
		};
		if (button(playing ? SEDX_ICON_PAUSE : SEDX_ICON_PLAY, playing ? Tr("Pause") : Tr("Play"), "PlayTraffic"))
		{
			if (playing)
				TrafficPlayer::Pause();
			else
				TrafficPlayer::Play();
		}
		ImGui::SameLine();
		if (button(SEDX_ICON_STEP_FORWARD, Tr("Step"), "StepTraffic"))
			TrafficPlayer::StepBy(ImGui::GetIO().KeyShift ? -1.0 : 1.0);
		EditorUI::ItemTooltip("One second on (Shift: back), then paused");
		ImGui::SameLine();
		ImGui::BeginDisabled(!TrafficPlayer::HasRun());
		if (button(SEDX_ICON_FAST_BACKWARD, Tr("Reset"), "ResetTraffic"))
		{
			TrafficPlayer::Pause();
			TrafficPlayer::Reset();
		}
		ImGui::EndDisabled();
		EditorUI::ItemTooltip("Back to the start; the aircraft leave the viewport until it plays again");

		ImGui::SameLine(0.0f, 16.0f * dpi);
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(Tr("Speed"));
		ImGui::SameLine();
		ImGui::SetNextItemWidth(70.0f * dpi);
		if (ImGui::BeginCombo("##Speed", (std::to_string(static_cast<int>(playback.GetSpeed())) + "x").c_str()))
		{
			for (const int speed : { 1, 2, 5, 10, 20, 30, 60 })
			{
				if (ImGui::Selectable((std::to_string(speed) + "x").c_str(), speed == static_cast<int>(playback.GetSpeed())))
					TrafficPlayer::SetSpeed(speed);
			}
			ImGui::EndCombo();
		}

		// An hour, and more once it gets there
		int seconds = static_cast<int>(playback.GetSeconds());
		const int longest = std::clamp((static_cast<int>(std::max(playback.GetEndSeconds(), playback.GetSeconds())) / 3600 + 1) * 3600, 3600, static_cast<int>(TrafficPlayback::MOST_SECONDS));
		ImGui::SameLine(0.0f, 16.0f * dpi);
		if (ImGui::GetContentRegionAvail().x < 220.0f * dpi)
			ImGui::NewLine();
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(Clock(playback.GetSeconds()).c_str());
		ImGui::SameLine();
		const std::string end = Clock(longest);
		ImGui::SetNextItemWidth(std::max(80.0f * dpi, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(end.c_str()).x - ImGui::GetStyle().ItemSpacing.x));
		// TRANSLATORS: On the timeline while the simulation works its way to the time picked there: {} is how far it is
		const std::string shown = playback.IsWorking() ? TrF("Working out {}", Clock(static_cast<double>(playback.GetRun().GetSteps()) / TrafficSimulation::STEPS_PER_SECOND)) : std::string();
		if (ImGui::SliderInt("##TrafficTimeline", &seconds, 0, longest, shown.empty() ? "" : shown.c_str(), ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput))
			TrafficPlayer::SeekTo(seconds);
		EditorUI::ItemTooltip("Drag to another time. Where the run hasn't been yet it is worked out first");
		ImGui::SameLine();
		ImGui::TextDisabled("%s", end.c_str());
	}

	void TrafficPanel::DrawAircraft()
	{
		if (!EditorUI::SectionHeader("AIRCRAFT"))
			return;
		if (!TrafficPlayer::HasRun())
		{
			EditorUI::EmptyState("Press Play to see aircraft land, taxi, park and leave as this airport has them do");
			return;
		}
		if (const Msg *nothing = TrafficPlayer::GetNothingToRun())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::ToStyle(EditorTheme::Palette::Warning));
			ImGui::TextWrapped("%s", Tr(*nothing));
			ImGui::PopStyleColor();
			return;
		}
		const TrafficSimulation &run = TrafficPlayer::GetPlayback().GetRun();
		const TrafficCounts &counts = run.GetCounts();
		std::vector<const TrafficAircraft *> rows;
		std::int64_t parked = 0;
		for (const TrafficAircraft &aircraft : run.GetAircraft())
		{
			const bool standing = aircraft.phase == TrafficPhase::Parked && aircraft.wait == TrafficWait::None;
			parked += standing ? 1 : 0;
			if (!standing || m_Parked || aircraft.id == TrafficPlayer::GetSelected())
				rows.push_back(&aircraft);
		}
		const std::int64_t moving = static_cast<std::int64_t>(run.GetAircraft().size()) - parked;
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(TrNF("{} moving", "{} moving", moving, moving).c_str());
		ImGui::SameLine();
		// TRANSLATORS: Shows the parked aircraft in the list too: {} is how many there are
		ImGui::Checkbox((TrNF("{} parked", "{} parked", parked, parked) + "###Parked").c_str(), &m_Parked);
		// The rest goes on where there is room for it, else on the next line
		const float dpi = ImGui::GetStyle().FontScaleDpi;
		const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
		const auto place = [&](const char *text, const float spacing, const bool checkbox = true)
		{
			const float width = ImGui::CalcTextSize(text, nullptr, true).x + (checkbox ? ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x : 0.0f);
			if (ImGui::GetItemRectMax().x + spacing * dpi + width <= right)
				ImGui::SameLine(0.0f, spacing * dpi);
			else
				ImGui::AlignTextToFramePadding();
			return text;
		};
		const std::string done = TrF("Arrived {}, left {}, went around {}", counts.arrived, counts.departed, counts.goArounds);
		ImGui::TextDisabled("%s", place(done.c_str(), 16.0f, false));
		const uint32_t selected = TrafficPlayer::GetSelected();
		bool follow = TrafficPlayer::IsFollowing();
		ImGui::BeginDisabled(selected == 0);
		if (ImGui::Checkbox(place(TrL("Follow"), 16.0f), &follow))
			TrafficPlayer::Follow(follow);
		ImGui::EndDisabled();
		EditorUI::ItemTooltip("Move the camera along with the picked aircraft; turn and zoom around it as usual");
		TrafficPlayer::Options &options = TrafficPlayer::GetOptions();
		ImGui::Checkbox(place(TrL("Models"), 8.0f), &options.models);
		EditorUI::ItemTooltip("Aircraft from X-Plane's library where it has one of that kind and size, else flat shapes");
		ImGui::Checkbox(place(TrL("Names"), 8.0f), &options.labels);
		EditorUI::ItemTooltip("Callsigns beside the aircraft that aren't parked");

		const float height = m_Wide ? std::max(100.0f * dpi, ImGui::GetContentRegionAvail().y) : 220.0f * dpi;
		if (!ImGui::BeginTable("##Aircraft", 5, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable, ImVec2(0.0f, height)))
			return;
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn(TrL("Aircraft"), ImGuiTableColumnFlags_WidthStretch, 1.1f);
		// TRANSLATORS: Column heading: what an aircraft is doing ("Taxiing out")
		ImGui::TableSetupColumn(TrL("Doing"), ImGuiTableColumnFlags_WidthStretch, 1.2f);
		ImGui::TableSetupColumn(TrL("Runway"), ImGuiTableColumnFlags_WidthStretch, 0.6f);
		ImGui::TableSetupColumn(TrL("Ramp start"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
		ImGui::TableSetupColumn(TrL("Waiting for"), ImGuiTableColumnFlags_WidthStretch, 1.8f);
		ImGui::TableHeadersRow();

		const AptAirport &airport = EditorAirports::GetDocument()->airport;
		const auto shown = std::ranges::find_if(rows, [&](const TrafficAircraft *aircraft) { return aircraft->id == selected; });
		const bool reveal = shown != rows.end() && static_cast<int>(selected) != m_ShownAircraft;		// Picked in the viewport
		m_ShownAircraft = static_cast<int>(selected);
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(rows.size()));
		if (reveal)
			clipper.IncludeItemByIndex(static_cast<int>(shown - rows.begin()));
		uint32_t picked = 0;
		while (clipper.Step())
		{
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
			{
				const TrafficAircraft &aircraft = *rows[static_cast<size_t>(i)];
				ImGui::PushID(static_cast<int>(aircraft.id));
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::ToStyle(TrafficOverlay::GetAircraftColor(aircraft.phase, aircraft.departing, aircraft.airline)));
				if (ImGui::Selectable((TrafficPlayer::GetName(aircraft.id, aircraft.airline, aircraft.type) + "###Row").c_str(), aircraft.id == selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick))
				{
					picked = aircraft.id;
					if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
						follow = true;
				}
				ImGui::PopStyleColor();
				if (reveal && aircraft.id == selected)
					ImGui::SetScrollHereY();
				EditorUI::ItemTooltip("Click to pick it, double-click to follow it; F frames it");
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(Tr(GetTrafficPhaseName(aircraft.phase)));
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(aircraft.runway.c_str());
				ImGui::TableNextColumn();
				if (aircraft.rampStart >= 0 && aircraft.rampStart < static_cast<int>(airport.startups.size()))
				{
					const std::string name = RampName(airport, aircraft.rampStart);
					if (aircraft.choice == RampChoice::Own)
						ImGui::TextUnformatted(name.c_str());
					else
					{
						ImGui::TextColored(EditorTheme::ToStyle(EditorTheme::Palette::Warning), "%s", name.c_str());
						EditorUI::ItemTooltip(aircraft.choice == RampChoice::Unlisted ? Text("Not one of its airline's: it takes any airline") : Text("Not one of its airline's: it is for other airlines"));
					}
				}
				ImGui::TableNextColumn();
				if (const std::string wait = TrafficPlayer::GetWaitText(aircraft); !wait.empty())
				{
					const bool jammed = aircraft.waitedSteps >= 300 * TrafficSimulation::STEPS_PER_SECOND;
					ImGui::TextColored(EditorTheme::ToStyle(jammed ? EditorTheme::Palette::Error : EditorTheme::Palette::Warning), "%s (%s)", wait.c_str(), Minutes(aircraft.waitedSteps).c_str());
				}
				ImGui::PopID();
			}
		}
		ImGui::EndTable();
		if (picked != 0)
		{
			const bool following = follow;
			TrafficPlayer::Select(picked);
			TrafficPlayer::Follow(following);
			m_ShownAircraft = static_cast<int>(picked);	// Already in view
		}
	}

	void TrafficPanel::DrawScenario()
	{
		if (!EditorUI::SectionHeader("TRAFFIC"))
			return;
		TrafficScenario &scenario = TrafficPlayer::GetScenario();
		if (!EditorUI::BeginPropertyGrid("##Scenario", LABEL_WIDTH))
			return;
		EditorUI::PropertyLabel("Arrivals");
		// TRANSLATORS: A number of aircraft an hour. Keep the %d
		ImGui::SliderInt("##Arrivals", &scenario.arrivalsPerHour, 0, 60, Tr("%d an hour"), ImGuiSliderFlags_AlwaysClamp);
		EditorUI::PropertyLabel("Departures");
		ImGui::SliderInt("##Departures", &scenario.departuresPerHour, 0, 60, Tr("%d an hour"), ImGuiSliderFlags_AlwaysClamp);
		EditorUI::PropertyLabel("Sizes");
		const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
		const float width = (ImGui::GetContentRegionAvail().x - spacing * (WIDTH_CLASS_COUNT - 1)) / WIDTH_CLASS_COUNT;
		for (int size = 0; size < WIDTH_CLASS_COUNT; ++size)
		{
			ImGui::PushID(size);
			if (size > 0)
				ImGui::SameLine(0.0f, spacing);
			ImGui::SetNextItemWidth(width);
			const std::string format = std::string(1, GetWidthClassLetter(size)) + " %d%%";
			ImGui::DragInt("##Share", &scenario.sizeShares[static_cast<size_t>(size)], 1.0f, 0, 100, format.c_str(), ImGuiSliderFlags_AlwaysClamp);
			EditorUI::ItemTooltip("How many of the aircraft of this size the ramp starts have room for: 0 for none of them");
			ImGui::PopID();
		}
		EditorUI::PropertyLabel("Parked");
		// TRANSLATORS: How many of the ramp starts have an aircraft on them when the simulation starts. Keep the %d%%
		ImGui::SliderInt("##Parked", &scenario.parkedShare, 0, 100, Tr("%d%% at the start"), ImGuiSliderFlags_AlwaysClamp);
		EditorUI::ItemTooltip("The share of the ramp starts with an aircraft on them at the start, each of an airline its ramp start lists");
		EditorUI::PropertyLabel("Gates full");
		static constexpr Msg OVERFLOWS[] = { TrNoop("Wait for one of its own"), TrNoop("Take one for any airline"), TrNoop("Take any ramp start") };
		if (ImGui::BeginCombo("##Overflow", Tr(OVERFLOWS[static_cast<size_t>(scenario.overflow)])))
		{
			for (size_t i = 0; i < std::size(OVERFLOWS); ++i)
			{
				if (ImGui::Selectable((std::string(Tr(OVERFLOWS[i])) + "###Overflow" + std::to_string(i)).c_str(), i == static_cast<size_t>(scenario.overflow)))
					scenario.overflow = static_cast<RampOverflow>(i);
			}
			ImGui::EndCombo();
		}
		EditorUI::ItemTooltip("What an arrival does when none of its airline's ramp starts that fit is free. X-Plane's documentation doesn't say what it does");
		EditorUI::PropertyLabel("Seed");
		int seed = static_cast<int>(scenario.seed);
		if (ImGui::InputInt("##Seed", &seed))
			scenario.seed = static_cast<uint32_t>(std::max(0, seed));
		EditorUI::ItemTooltip("The same airport, traffic, weather and seed run the same way every time. Another seed brings other aircraft at other times");
		EditorUI::EndPropertyGrid();
		ImGui::TextDisabled("%s", Tr("Changes here start the run over."));
		ImGui::TextDisabled("%s", Tr("Some of this is estimated"));
		EditorUI::ItemTooltip("apt.dat's documentation says which runways a flow uses, and which aircraft a taxi line and a ramp start take. It doesn't say which exit "
			"an aircraft takes, which way it is pushed back, how fast and how close together aircraft move, who goes first, how many aircraft are parked "
			"at the start or where they go when their airline's gates are full: X-Plane may do that differently");
	}

	void TrafficPanel::DrawJams()
	{
		const std::vector<TrafficJam> &jams = TrafficPlayer::GetPlayback().GetRun().GetJams();
		if (jams.empty() || !EditorUI::SectionHeader("STUCK AIRCRAFT"))
			return;
		ImGui::TextWrapped("%s", Tr("These blocked each other for minutes. The run let one go by to carry on; in X-Plane they may stay stuck."));
		for (size_t i = 0; i < jams.size(); ++i)
		{
			const TrafficJam jam = jams[i];
			ImGui::PushID(static_cast<int>(i));
			// TRANSLATORS: Two simulated aircraft that got stuck at a time: "00:41:10  UAL184 and #15"
			if (ImGui::Selectable(TrF("{}  {} and {}", Clock(static_cast<double>(jam.step) / TrafficSimulation::STEPS_PER_SECOND), TrafficPlayer::GetShortName(jam.aircraft, jam.airline),
				TrafficPlayer::GetShortName(jam.other, jam.otherAirline)).c_str()))
			{
				GoTo(jam.step, jam.position);
				ImGui::PopID();
				break;		// The run is another one from here
			}
			EditorUI::ItemTooltip("Click to go to that time and place");
			ImGui::PopID();
		}
	}

	// -------------------------------------------------------

	void TrafficPanel::DrawAirlines()
	{
		EditorTraffic::Overlays &overlays = EditorTraffic::GetOverlays();
		ImGui::Checkbox(TrL("Show in viewport##Airlines"), &overlays.airlines);
		EditorUI::ItemTooltip("Colors ramp starts and aircraft by airline, and writes the airlines beside the ramp starts");
		ImGui::SameLine(0.0f, 16.0f * ImGui::GetStyle().FontScaleDpi);
		ImGui::BeginDisabled(!overlays.airlines || EditorTraffic::GetSelectedAirline().empty());
		ImGui::Checkbox(TrL("Only the picked one"), &overlays.oneAirline);
		ImGui::EndDisabled();
		EditorUI::ItemTooltip("Shows only the ramp starts, the aircraft and their ways of the airline picked in the list");
		if (EditorTraffic::GetAirlines().empty())
		{
			EditorUI::EmptyState("No ramp start of this airport lists an airline: any aircraft that fits parks there");
			return;
		}
		DrawColumns("##AirlineColumns", 1.6f, [this] { DrawAirlineList(); }, [this]
		{
			DrawAirline();
			DrawDiversions();
		});
	}

	void TrafficPanel::DrawAirlineList()
	{
		const std::vector<AirportAirline> &airlines = EditorTraffic::GetAirlines();
		const std::vector<TrafficAirline> ran = TrafficPlayer::GetPlayback().GetRun().GetAirlines();
		const float dpi = ImGui::GetStyle().FontScaleDpi;
		struct Column
		{
			Msg name, tooltip;
		};
		static constexpr Column COLUMNS[] = {
			{ TrNoop("Airline"), TrNoop("Its ICAO code, in its color in the viewport") },
			{ TrNoop("Ramp starts"), TrNoop("How many list it") },
			// TRANSLATORS: Column heading: an airline's share of all arrivals
			{ Ctx("airline-list", "Traffic"), TrNoop("Its share of the arrivals: as many as it has ramp starts, unless you change that") },
			// TRANSLATORS: Column heading: how many of an airline's ramp starts have an aircraft
			{ Ctx("airline-list", "Taken"), TrNoop("How many of its ramp starts have an aircraft on them or on its way there") },
			// TRANSLATORS: Column heading: how many aircraft of an airline have arrived
			{ Ctx("airline-list", "In"), TrNoop("Arrived and parked") },
			// TRANSLATORS: Column heading: how many aircraft of an airline have left
			{ Ctx("airline-list", "Out"), TrNoop("Took off and left") },
			// TRANSLATORS: Column heading: how long an airline's arrivals waited for a gate
			{ Ctx("airline-list", "Wait"), TrNoop("How long its arrivals waited for a ramp start, minutes and seconds on average") },
			// TRANSLATORS: Column heading: how many aircraft of an airline parked where it has no gate
			{ Ctx("airline-list", "Elsewhere"), TrNoop("How many of its arrivals parked at a ramp start that doesn't list it") },
		};
		const std::int64_t open = std::ranges::count_if(EditorTraffic::GetRampMarks(), [](const EditorTraffic::RampMark &ramp) { return ramp.airlines.empty(); });
		const float footer = ImGui::GetTextLineHeightWithSpacing();
		const float height = m_Wide ? std::max(100.0f * dpi, ImGui::GetContentRegionAvail().y - footer) : 220.0f * dpi;
		if (ImGui::BeginTable("##Airlines", static_cast<int>(std::size(COLUMNS)), ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable, ImVec2(0.0f, height)))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			for (const Column &column : COLUMNS)
				ImGui::TableSetupColumn(TrL(column.name));
			ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
			for (int i = 0; i < static_cast<int>(std::size(COLUMNS)); ++i)
			{
				ImGui::TableSetColumnIndex(i);
				ImGui::TableHeader(ImGui::TableGetColumnName(i));
				EditorUI::ItemTooltip(Text(COLUMNS[i].tooltip));
			}
			const auto count = [](const uint32_t number, const bool warn = false)
			{
				ImGui::TableNextColumn();
				if (warn && number > 0)
					ImGui::TextColored(EditorTheme::ToStyle(EditorTheme::Palette::Warning), "%u", number);
				else
					ImGui::Text("%u", number);
			};
			std::string picked;
			for (const AirportAirline &airline : airlines)
			{
				ImGui::PushID(airline.code.c_str());
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::ToStyle(TrafficOverlay::GetAirlineColor(airline.code)));
				const bool selected = airline.code == EditorTraffic::GetSelectedAirline();
				if (ImGui::Selectable((CapitalizeAirline(airline.code) + "###Airline").c_str(), selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick))
				{
					picked = airline.code;
					if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
					{
						EditorTraffic::SelectAirline(airline.code);
						EditorTraffic::FrameAirline();
					}
				}
				ImGui::PopStyleColor();
				EditorUI::ItemTooltip("Click to pick it, double-click to see all of its ramp starts");
				count(static_cast<uint32_t>(airline.rampStarts.size()));
				const auto did = std::ranges::find(ran, airline.code, &TrafficAirline::code);
				if (did != ran.end())
				{
					ImGui::TableNextColumn();
					ImGui::Text("%.0f%%", did->share);
					count(did->occupied);
					count(did->arrived);
					count(did->departed);
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(did->looked > 0 ? Minutes(did->waitedSteps / did->looked).c_str() : "-");
					count(did->elsewhere, true);
				}
				ImGui::PopID();
			}
			ImGui::EndTable();
			if (!picked.empty())
				EditorTraffic::SelectAirline(picked);
		}
		if (open > 0)
			ImGui::TextDisabled("%s", TrNF("{} ramp start lists none and takes any airline", "{} ramp starts list none and take any airline", open, open).c_str());
	}

	void TrafficPanel::DrawAirline()
	{
		if (!EditorUI::SectionHeader("AIRLINE"))
			return;
		const std::vector<AirportAirline> &airlines = EditorTraffic::GetAirlines();
		const auto airline = std::ranges::find(airlines, EditorTraffic::GetSelectedAirline(), &AirportAirline::code);
		if (airline == airlines.end())
		{
			EditorUI::EmptyState("Pick an airline in the list to change what it flies");
			return;
		}
		if (!EditorUI::BeginPropertyGrid("##Airline", LABEL_WIDTH))
			return;
		EditorUI::PropertyLabel("Airline");
		ImGui::TextColored(EditorTheme::ToStyle(TrafficOverlay::GetAirlineColor(airline->code)), "%s", CapitalizeAirline(airline->code).c_str());
		const auto list = [](std::string &text, const std::string &name, const int number)
		{
			text += (text.empty() ? "" : ", ") + name + " " + std::to_string(number);
		};
		std::string sizes, operations;
		for (int size = 0; size < WIDTH_CLASS_COUNT; ++size)
		{
			if (airline->sizes[static_cast<size_t>(size)] > 0)
				list(sizes, std::string(1, GetWidthClassLetter(size)), airline->sizes[static_cast<size_t>(size)]);
		}
		for (const auto &[operation, number] : airline->operations)
			list(operations, operation, number);
		EditorUI::PropertyLabel("Ramp starts");
		ImGui::TextWrapped("%s", sizes.empty() ? "-" : sizes.c_str());
		EditorUI::ItemTooltip("How many of them take aircraft up to each size");
		EditorUI::PropertyLabel("Operation");
		ImGui::TextWrapped("%s", operations.empty() ? "-" : operations.c_str());
		EditorUI::ItemTooltip("How many of them have each operation type");

		AirlineTraffic traffic = EditorTraffic::GetAirlineTraffic(airline->code);
		const AirlineTraffic before = traffic;
		EditorUI::PropertyLabel("Traffic");
		ImGui::SliderInt("##Share", &traffic.share, 0, 400, "%d%%", ImGuiSliderFlags_AlwaysClamp);
		EditorUI::ItemTooltip("100% is what its number of ramp starts gives it, 200% twice as much, 0% none");
		EditorUI::PropertyLabel("Fleet");
		bool usual = traffic.fleet.empty();
		const std::vector<AircraftType> &types = GetTrafficAircraftTypes();
		if (ImGui::Checkbox(TrL("What its ramp starts take"), &usual))
		{
			traffic.fleet.clear();
			if (!usual)
			{
				// From what it was: as many of each type as ramp starts take it
				const std::vector<AptStartup> &startups = EditorAirports::GetDocument()->airport.startups;
				for (const AircraftType &type : types)
				{
					traffic.fleet.push_back(static_cast<int>(std::ranges::count_if(airline->rampStarts, [&](const uint32_t ramp) { return ramp < startups.size() && TakesAircraft(startups[ramp], type); })));
				}
			}
		}
		EditorUI::ItemTooltip("Off: set how many of each type it flies, compared with the others");
		if (!traffic.fleet.empty())
		{
			traffic.fleet.resize(types.size(), 0);
			for (size_t i = 0; i < types.size(); ++i)
			{
				EditorUI::PropertyLabel("");
				ImGui::PushID(static_cast<int>(i));
				ImGui::DragInt("##Fleet", &traffic.fleet[i], 0.2f, 0, 999, (TypeName(types[i]) + ": %d").c_str(), ImGuiSliderFlags_AlwaysClamp);
				ImGui::PopID();
			}
		}
		if (!(traffic == before))
			EditorTraffic::SetAirlineTraffic(traffic);

		const std::vector<TrafficAirline> ran = TrafficPlayer::GetPlayback().GetRun().GetAirlines();
		if (const auto did = std::ranges::find(ran, airline->code, &TrafficAirline::code); did != ran.end() && did->ranOut > 0)
		{
			const std::int64_t number = did->ranOut;
			EditorUI::PropertyLabel("Gates full");
			ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::ToStyle(EditorTheme::Palette::Warning));
			ImGui::TextWrapped("%s", TrNF("{} arrival found all of its ramp starts that fit taken", "{} arrivals found all of its ramp starts that fit taken", number, number).c_str());
			ImGui::PopStyleColor();
		}
		EditorUI::EndPropertyGrid();
		if (ImGui::Button(TrL("Show its ramp starts")))
			EditorTraffic::FrameAirline();
		ImGui::TextDisabled("%s", Tr("Changes here start the run over."));
	}

	void TrafficPanel::DrawDiversions()
	{
		if (!EditorUI::SectionHeader("PARKED ELSEWHERE"))
			return;
		const std::vector<TrafficDiversion> &diversions = TrafficPlayer::GetPlayback().GetRun().GetDiversions();
		if (!TrafficPlayer::HasRun())
		{
			EditorUI::EmptyState("Press Play in the Simulation tab to see which aircraft don't get a ramp start of their airline");
			return;
		}
		if (diversions.empty())
		{
			EditorUI::EmptyState("Every arrival parked at a ramp start for its airline so far");
			return;
		}
		const float height = m_Wide ? std::max(80.0f * ImGui::GetStyle().FontScaleDpi, ImGui::GetContentRegionAvail().y) : 160.0f * ImGui::GetStyle().FontScaleDpi;
		if (!ImGui::BeginTable("##Diversions", 4, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable, ImVec2(0.0f, height)))
			return;
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn(TrL("Time"), ImGuiTableColumnFlags_WidthStretch, 0.7f);
		ImGui::TableSetupColumn(TrL("Aircraft"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
		ImGui::TableSetupColumn(TrL("Ramp start"), ImGuiTableColumnFlags_WidthStretch, 0.9f);
		ImGui::TableSetupColumn(TrL("Why"), ImGuiTableColumnFlags_WidthStretch, 1.8f);
		ImGui::TableHeadersRow();
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(diversions.size()));
		std::optional<TrafficDiversion> picked;
		while (clipper.Step())
		{
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
			{
				const TrafficDiversion &diversion = diversions[static_cast<size_t>(i)];
				ImGui::PushID(i);
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				if (ImGui::Selectable((Clock(static_cast<double>(diversion.step) / TrafficSimulation::STEPS_PER_SECOND) + "###Row").c_str(), false, ImGuiSelectableFlags_SpanAllColumns))
					picked = diversion;
				EditorUI::ItemTooltip("Click to go to that time and place");
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(TrafficPlayer::GetName(diversion.aircraft, diversion.airline, diversion.type).c_str());
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(diversion.rampStart.c_str());
				ImGui::TableNextColumn();
				std::string why;
				if (diversion.airline.empty())
					why = Tr("No ramp start for any airline was free");
				else if (diversion.noneFits)
					why = TrF("No ramp start for {} takes a {}", CapitalizeAirline(diversion.airline), TypeName(diversion.type));
				else
					why = TrF("All ramp starts for {} that fit were taken", CapitalizeAirline(diversion.airline));
				if (diversion.choice == RampChoice::Other)
				{
					// TRANSLATORS: {} is a sentence such as "All ramp starts for UAL that fit were taken"; "This one" is the ramp start the aircraft took instead
					why = TrF("{}. This one is for other airlines", why);
				}
				ImGui::TextUnformatted(why.c_str());
				if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip) && ImGui::CalcTextSize(why.c_str()).x > ImGui::GetColumnWidth())
					ImGui::SetTooltip("%s", why.c_str());
				ImGui::PopID();
			}
		}
		ImGui::EndTable();
		if (picked)
			GoTo(picked->step, picked->position);
	}
}

// -------------------------------------------------------
