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
 * AirlineTests.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "TrafficTestAirport.h"
#include <SceneryEditorX/xplane/xp_airlines.h>
#include <SceneryEditorX/xplane/xp_traffic_sim.h>
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

// -------------------------------------------------------

using namespace SceneryEditorX::XPlane;

namespace
{
	/** @brief An airport with ramp starts of a size for some airlines each. */
	struct Ramps : TrafficTest::Field
	{
		void Add(const std::string &width, const std::string &airlines, const std::string &operation = "airline")
		{
			AptStartup &ramp = Ramp("Gate " + std::to_string(airport.startups.size() + 1), 0, 0, 0.0f, width);
			ramp.airlines = airlines;
			ramp.operationType = operation;
		}
	};

	/** @brief The small airport with a row of gates for size C jets along its apron lane, for some airlines each. */
	struct Gates : TrafficTest::CompleteField
	{
		explicit Gates(const std::vector<std::string> &airlines)
		{
			airport.startups.clear();
			for (size_t i = 0; i < airlines.size(); ++i)
			{
				AptStartup &gate = Ramp("Gate " + std::to_string(i + 1), 1020.0 + 45.0 * static_cast<double>(i), 420, 0.0f);
				gate.airlines = airlines[i];
				gate.aircraftTypes = "jets";
			}
		}

		[[nodiscard]] TrafficSimulation Start(const TrafficScenario &scenario) const { return { airport, projection, scenario }; }

		[[nodiscard]] bool Lists(const int rampStart, const std::string &airline) const
		{
			const std::vector<std::string> codes = GetAirlineCodes(airport.startups[static_cast<size_t>(rampStart)].airlines);
			return std::find(codes.begin(), codes.end(), airline) != codes.end();
		}
	};

	TrafficScenario Traffic(const int arrivals, const int departures, const int parked = 0, const RampOverflow overflow = RampOverflow::Unlisted)
	{
		TrafficScenario scenario;
		scenario.weather.windDirection = 270;
		scenario.weather.windSpeedKnots = 10;
		scenario.arrivalsPerHour = arrivals;
		scenario.departuresPerHour = departures;
		scenario.parkedShare = parked;
		scenario.overflow = overflow;
		return scenario;
	}

	/** @brief Goes on for some minutes. */
	void Run(TrafficSimulation &run, const int minutes)
	{
		for (uint32_t i = 0; i < static_cast<uint32_t>(minutes) * 60 * TrafficSimulation::STEPS_PER_SECOND; ++i)
			run.Step();
	}

	/** @brief How many of a run's aircraft are parked for each airline. */
	std::map<std::string, int> CountParked(const TrafficSimulation &run)
	{
		std::map<std::string, int> parked;
		for (const TrafficAircraft &aircraft : run.GetAircraft())
			parked[aircraft.airline] += aircraft.phase == TrafficPhase::Parked ? 1 : 0;
		return parked;
	}

	/** @brief The lines of a parked aircraft's body, nose to tail, and wings, tip to tip. */
	std::pair<std::pair<Point2, Point2>, std::pair<Point2, Point2>> GetLines(const TrafficSimulation &run, const TrafficAircraft &aircraft)
	{
		const TrafficPose pose = run.GetPose(aircraft);
		const AircraftShape shape = GetAircraftShape(aircraft.type);
		const double heading = pose.heading * 3.14159265358979323846 / 180.0;
		const auto at = [&](const double ahead, const double right)
		{
			return Point2{ pose.position.x + std::sin(heading) * ahead + std::cos(heading) * right, pose.position.z - std::cos(heading) * ahead + std::sin(heading) * right };
		};
		const double wings = shape.nose - shape.length / 2.0;
		return { { at(shape.nose, 0.0), at(shape.nose - shape.length, 0.0) }, { at(wings, -shape.wingspan / 2.0), at(wings, shape.wingspan / 2.0) } };
	}

	double GetDistance(const Point2 &point, const std::pair<Point2, Point2> &line)
	{
		const double x = line.second.x - line.first.x, z = line.second.z - line.first.z;
		const double part = std::clamp(((point.x - line.first.x) * x + (point.z - line.first.z) * z) / (x * x + z * z), 0.0, 1.0);
		return std::hypot(point.x - line.first.x - x * part, point.z - line.first.z - z * part);
	}

	/** @brief True when one line runs through another, half a meter or more past it on both sides. */
	bool IsThrough(const std::pair<Point2, Point2> &a, const std::pair<Point2, Point2> &b)
	{
		const auto side = [](const std::pair<Point2, Point2> &line, const Point2 &point)
		{
			const double x = line.second.x - line.first.x, z = line.second.z - line.first.z;
			return (x * (point.z - line.first.z) - z * (point.x - line.first.x)) / std::hypot(x, z);
		};
		const auto parts = [&](const std::pair<Point2, Point2> &line, const std::pair<Point2, Point2> &ends)
		{
			const double first = side(line, ends.first), second = side(line, ends.second);
			return std::min(first, second) < -0.5 && std::max(first, second) > 0.5;
		};
		return parts(a, b) && parts(b, a);
	}

	/** @brief Pairs of parked aircraft that stand through each other, or with one's nose or tail at the other's body. */
	int CountThrough(const TrafficSimulation &run)
	{
		int count = 0;
		const std::vector<TrafficAircraft> &all = run.GetAircraft();
		for (size_t i = 0; i < all.size(); ++i)
		{
			for (size_t j = i + 1; j < all.size(); ++j)
			{
				if (all[i].phase != TrafficPhase::Parked || all[j].phase != TrafficPhase::Parked)
					continue;
				const auto [bodyA, wingsA] = GetLines(run, all[i]);
				const auto [bodyB, wingsB] = GetLines(run, all[j]);
				const double apart = std::min({ GetDistance(bodyA.first, bodyB), GetDistance(bodyA.second, bodyB), GetDistance(bodyB.first, bodyA), GetDistance(bodyB.second, bodyA) });
				count += apart < 1.0 || IsThrough(bodyA, bodyB) || IsThrough(bodyA, wingsB) || IsThrough(wingsA, bodyB) ? 1 : 0;
			}
		}
		return count;
	}

	TrafficAirline Find(const TrafficSimulation &run, const std::string &code)
	{
		for (const TrafficAirline &airline : run.GetAirlines())
		{
			if (airline.code == code)
				return airline;
		}
		FAIL("No airline " << code);
		return {};
	}
}

TEST_CASE("Airline codes are shown in capitals", "[xplane][traffic][airlines]")
{
	CHECK(CapitalizeAirline("ual") == "UAL");
	CHECK(CapitalizeAirline("9x") == "9X");
	CHECK(CapitalizeAirline("").empty());
}

TEST_CASE("Airline codes are read off a ramp start", "[xplane][traffic][airlines]")
{
	CHECK(GetAirlineCodes("").empty());
	CHECK(GetAirlineCodes("  ").empty());
	CHECK(GetAirlineCodes("ual") == std::vector<std::string>{ "ual" });
	CHECK(GetAirlineCodes("ual  SWA\tual dal ") == std::vector<std::string>{ "ual", "swa", "dal" });
	CHECK(SplitAirlines("ual  SWA\tual") == std::vector<std::string_view>{ "ual", "SWA", "ual" });
}

TEST_CASE("An airport's airlines are the ones its ramp starts list", "[xplane][traffic][airlines]")
{
	Ramps field;
	CHECK(GetAirlines(field.airport).empty());
	field.Add("C", "swa ual");
	field.Add("E", "ual");
	field.Add("C", "");
	field.Add("C", "UAL dal ual", "cargo");
	field.Add("C", "dal");
	const std::vector<AirportAirline> airlines = GetAirlines(field.airport);
	REQUIRE(airlines.size() == 3);
	CHECK(airlines[0].code == "ual");
	CHECK(airlines[0].rampStarts == std::vector<uint32_t>{ 0, 1, 3 });
	CHECK(airlines[0].sizes == std::array<int, WIDTH_CLASS_COUNT>{ 0, 0, 2, 0, 1, 0 });
	CHECK(airlines[0].operations == std::vector<std::pair<std::string, int>>{ { "airline", 2 }, { "cargo", 1 } });
	CHECK(airlines[1].code == "dal");
	CHECK(airlines[2].code == "swa");

	SECTION("with a ramp start that doesn't say its size")
	{
		field.airport.startups[1].widthCode.clear();
		CHECK(GetAirlines(field.airport)[0].sizes == std::array<int, WIDTH_CLASS_COUNT>{ 0, 0, 2, 0, 0, 0 });
		CHECK(GetAirlines(field.airport)[0].rampStarts.size() == 3);
	}
	SECTION("none on a ramp start without a 1301 row")
	{
		field.airport.startups[0].hasMetadata = false;
		CHECK(GetAirlines(field.airport).size() == 2);
	}
}

TEST_CASE("The airlines of X-Plane's own airports are known", "[xplane][traffic][airlines]")
{
	for (const char *code : { "ual", "swa", "baw", "dlh", "qfa", "jal", "uae", "fdx" })
	{
		CAPTURE(code);
		CHECK(IsKnownAirline(code));
	}
	CHECK(IsKnownAirline("gol"));			// Only in its library
	for (const char *code : { "", "ua", "uai", "UAL", "ual ", "uall", "zzz", "   " })
	{
		CAPTURE(code);
		CHECK_FALSE(IsKnownAirline(code));
	}
}

TEST_CASE("A two-letter airline code has its ICAO code", "[xplane][traffic][airlines]")
{
	CHECK(GetIcaoAirline("ua") == "ual");
	CHECK(GetIcaoAirline("ba") == "baw");
	CHECK(GetIcaoAirline("5x") == "ups");
	CHECK(GetIcaoAirline("zz").empty());
	CHECK(GetIcaoAirline("").empty());
	for (char first = '0'; first <= 'z'; ++first)
	{
		for (char second = '0'; second <= 'z'; ++second)
		{
			const std::string iata{ first, second };
			CAPTURE(iata);
			if (const std::string_view icao = GetIcaoAirline(iata); !icao.empty())
				CHECK(IsKnownAirline(icao));
		}
	}
}

TEST_CASE("A misspelled airline code finds the airline it was meant to be", "[xplane][traffic][airlines]")
{
	Ramps field;
	field.Add("C", "ual dal uax");
	field.Add("C", "ual");
	const std::vector<AirportAirline> airlines = GetAirlines(field.airport);
	CHECK(SuggestAirline("ua", airlines) == "ual");		// IATA
	CHECK(SuggestAirline("ba", airlines) == "baw");		// ... of an airline that isn't here
	CHECK(SuggestAirline("uai", airlines) == "ual");	// One letter off, and off uax too: the one with more ramp starts
	CHECK(SuggestAirline("aul", airlines) == "ual");	// Swapped
	CHECK(SuggestAirline("dl", airlines) == "dal");
	CHECK(SuggestAirline("dall", airlines) == "dal");
	CHECK(SuggestAirline("xyz", airlines).empty());
	CHECK(SuggestAirline("", airlines).empty());

	// Not another code that isn't known either
	field.Add("C", "xya");
	CHECK(SuggestAirline("xyz", GetAirlines(field.airport)).empty());
}

TEST_CASE("Arrivals park at the ramp starts of their airline", "[xplane][traffic][airlines]")
{
	const Gates field({ "ual", "ual dal", "swa", "dal", "", "ual" });
	TrafficSimulation run = field.Start(Traffic(20, 20));
	std::set<uint32_t> parked;
	std::set<std::string> airlines;
	for (int i = 0; i < 4 * 3600 * 4; ++i)
	{
		run.Step();
		for (const TrafficAircraft &aircraft : run.GetAircraft())
		{
			if (aircraft.phase != TrafficPhase::Parked || !parked.insert(aircraft.id).second)
				continue;
			CAPTURE(aircraft.id, aircraft.airline, aircraft.rampStart, i);
			REQUIRE(aircraft.rampStart >= 0);
			airlines.insert(aircraft.airline);
			const bool open = field.airport.startups[static_cast<size_t>(aircraft.rampStart)].airlines.empty();
			const bool own = aircraft.airline.empty() ? open : field.Lists(aircraft.rampStart, aircraft.airline);
			CHECK((own || open));
			CHECK(aircraft.choice == (own ? RampChoice::Own : RampChoice::Unlisted));
		}
	}
	CHECK(parked.size() > 30);
	CHECK(airlines == std::set<std::string>{ "", "dal", "swa", "ual" });

	const std::vector<TrafficAirline> counts = run.GetAirlines();
	REQUIRE(counts.size() == 3);
	CHECK(counts[0].code == "ual");
	CHECK(counts[0].rampStarts == 3);
	CHECK(counts[1].code == "dal");
	CHECK(counts[1].rampStarts == 2);
	CHECK(counts[2].code == "swa");
	uint32_t arrived = 0, departed = 0, elsewhere = 0;
	for (const TrafficAirline &airline : counts)
	{
		CHECK(airline.arrived > 0);
		CHECK(airline.departed > 0);
		CHECK(airline.occupied <= airline.rampStarts);
		CHECK(airline.looked >= airline.arrived);
		CHECK(airline.elsewhere <= airline.arrived);
		arrived += airline.arrived;
		departed += airline.departed;
		elsewhere += airline.elsewhere;
	}
	CHECK(arrived <= run.GetCounts().arrived);
	CHECK(departed <= run.GetCounts().departed);
	CHECK(elsewhere == run.GetDiversions().size());
}

TEST_CASE("Airlines without a free ramp start do what the scenario says", "[xplane][traffic][airlines]")
{
	Gates field({ "ual", "dal", "", "ual" });
	const auto start = [&](const RampOverflow overflow)
	{
		TrafficScenario scenario = Traffic(30, 0, 0, overflow);
		scenario.airlines = { { "dal", 0, {} }, { "ual", 500, {} } };		// dal's gate stays free
		return field.Start(scenario);
	};

	SECTION("wait")
	{
		TrafficSimulation run = start(RampOverflow::Wait);
		Run(run, 60);
		CHECK(CountParked(run)["ual"] == 2);
		CHECK(CountParked(run)["dal"] == 0);
		CHECK(run.GetDiversions().empty());
		const TrafficAirline united = Find(run, "ual");
		CHECK(united.arrived == 2);
		CHECK(united.occupied == 2);
		CHECK(united.ranOut > 0);
		CHECK(united.ranOut == united.looked - 2);
		CHECK(united.waitedSteps > united.ranOut * 60 * 4);
		CHECK(std::ranges::any_of(run.GetAircraft(), [](const TrafficAircraft &aircraft) { return aircraft.airline == "ual" && aircraft.phase == TrafficPhase::Holding && aircraft.wait == TrafficWait::RampStart; }));
	}
	SECTION("take one that is for no airline")
	{
		field = Gates({ "ual", "dal", "", "", "", "" });		// Aircraft without an airline take some of the open ones
		TrafficSimulation run = start(RampOverflow::Unlisted);
		Run(run, 60);
		REQUIRE_FALSE(run.GetDiversions().empty());
		for (const TrafficDiversion &diversion : run.GetDiversions())
		{
			CHECK(diversion.airline == "ual");
			CHECK(diversion.choice == RampChoice::Unlisted);
			CHECK_FALSE(diversion.noneFits);
			CHECK(diversion.rampStart > "Gate 2");
			CHECK(diversion.step > 0);
			CHECK(diversion.type == AircraftType{ AircraftKind::Jet, 2 });
		}
		CHECK(Find(run, "ual").elsewhere == run.GetDiversions().size());
		CHECK(Find(run, "dal").occupied == 0);
	}
	SECTION("take any")
	{
		TrafficSimulation run = start(RampOverflow::Any);
		Run(run, 60);
		CHECK(CountParked(run)["ual"] + CountParked(run)[""] == 4);
		CHECK(Find(run, "dal").occupied == 1);
		const auto other = std::ranges::find_if(run.GetDiversions(), [](const TrafficDiversion &diversion) { return diversion.choice == RampChoice::Other; });
		REQUIRE(other != run.GetDiversions().end());
		CHECK(other->rampStart == "Gate 2");
	}
	SECTION("their own as soon as one is free")
	{
		TrafficScenario scenario = Traffic(30, 10, 0, RampOverflow::Wait);
		scenario.airlines = { { "dal", 0, {} } };
		TrafficSimulation run = field.Start(scenario);
		Run(run, 120);
		CHECK(Find(run, "ual").arrived > 2);
		CHECK(run.GetDiversions().empty());
	}
}

TEST_CASE("An airline flies the fleet it is given", "[xplane][traffic][airlines]")
{
	Gates field({ "ual", "dal", "ual" });
	field.airport.startups[1].widthCode = "E";
	const std::vector<AircraftType> &types = GetTrafficAircraftTypes();
	const auto fleet = [&](const AircraftType &type)
	{
		std::vector<int> numbers(types.size(), 0);
		numbers[static_cast<size_t>(std::ranges::find(types, type) - types.begin())] = 7;
		return numbers;
	};
	TrafficScenario scenario = Traffic(20, 0, 0, RampOverflow::Any);

	SECTION("smaller aircraft than its ramp starts take")
	{
		scenario.airlines = { { "ual", 100, fleet({ AircraftKind::Turboprop, 2 }) }, { "dal", 0, {} } };
		field.airport.startups[0].aircraftTypes = field.airport.startups[2].aircraftTypes = "jets|turboprops";
		TrafficSimulation run = field.Start(scenario);
		Run(run, 40);
		CHECK(CountParked(run)["ual"] >= 2);
		for (const TrafficAircraft &aircraft : run.GetAircraft())
			CHECK(aircraft.type == AircraftType{ AircraftKind::Turboprop, 2 });
	}
	SECTION("larger ones, that have to go elsewhere")
	{
		scenario.airlines = { { "ual", 100, fleet({ AircraftKind::Heavy, 4 }) }, { "dal", 0, {} } };
		field.airport.startups[1].aircraftTypes = "heavy|jets";
		TrafficSimulation run = field.Start(scenario);
		Run(run, 40);
		REQUIRE(run.GetDiversions().size() == 1);
		CHECK(run.GetDiversions()[0].noneFits);
		CHECK(run.GetDiversions()[0].choice == RampChoice::Other);
		CHECK(run.GetDiversions()[0].rampStart == "Gate 2");
		field.airport.startups[1].name.clear();
		run = field.Start(scenario);
		Run(run, 30);
		REQUIRE_FALSE(run.GetDiversions().empty());
		CHECK(run.GetDiversions()[0].rampStart == "#2");		// As the panel's lists call one without a name
		CHECK(std::ranges::count(run.GetPossibleAircraft(), AircraftUse{ { AircraftKind::Heavy, 4 }, "airline", "ual" }) == 1);
		CHECK(Find(run, "ual").ranOut == 0);		// It never had one for them
	}
	SECTION("none")
	{
		scenario.airlines = { { "ual", 100, std::vector<int>(types.size(), 0) } };
		TrafficSimulation run = field.Start(scenario);
		Run(run, 30);
		CHECK(CountParked(run)["ual"] == 0);
		CHECK(CountParked(run)["dal"] == 1);
	}
}

TEST_CASE("Airlines fly as often as their ramp starts and shares say", "[xplane][traffic][airlines]")
{
	const Gates field({ "ual", "ual", "ual dal", "" });
	const auto count = [&](const std::vector<AirlineTraffic> &airlines)
	{
		constexpr int RUNS = 600;
		std::map<std::string, double> first;
		for (uint32_t seed = 1; seed <= RUNS; ++seed)
		{
			TrafficScenario scenario = Traffic(120, 0);
			scenario.seed = seed;
			scenario.airlines = airlines;
			TrafficSimulation run = field.Start(scenario);
			while (run.GetAircraft().empty())
				run.Step();
			first[run.GetAircraft()[0].airline] += 100.0 / RUNS;
		}
		return first;
	};
	using Catch::Matchers::WithinAbs;
	const auto expected = [&](const std::vector<AirlineTraffic> &airlines, const std::string &code)
	{
		TrafficScenario scenario = Traffic(10, 10);
		scenario.airlines = airlines;
		return Find(field.Start(scenario), code).share;
	};
	CHECK_THAT(expected({}, "ual"), WithinAbs(56.25, 0.001));
	CHECK_THAT(expected({}, "dal"), WithinAbs(18.75, 0.001));
	CHECK_THAT(expected({ { "ual", 0, {} } }, "ual"), WithinAbs(0.0, 0.001));
	CHECK_THAT(expected({ { "ual", 0, {} } }, "dal"), WithinAbs(300.0 / 7.0, 0.001));
	CHECK_THAT(expected({ { "dal", 300, {} } }, "dal"), WithinAbs(900.0 / 22.0, 0.001));

	std::map<std::string, double> share = count({});
	CHECK_THAT(share[""], WithinAbs(25.0, 6.0));		// One ramp start of four
	CHECK_THAT(share["ual"], WithinAbs(56.25, 6.0));	// Of the others three parts, dal has one
	CHECK_THAT(share["dal"], WithinAbs(18.75, 6.0));

	share = count({ { "ual", 0, {} } });
	CHECK(share["ual"] == 0.0);
	CHECK_THAT(share["dal"], WithinAbs(43.0, 7.0));		// 18.75 next to 25

	// Gates of a size nobody asks for still bring the smaller aircraft an airline flies
	{
		const std::vector<AircraftType> &types = GetTrafficAircraftTypes();
		TrafficScenario scenario = Traffic(30, 30);
		scenario.sizeShares[2] = 0;
		scenario.airlines = { { "ual", 100, std::vector<int>(types.size(), 0) } };
		scenario.airlines[0].fleet[static_cast<size_t>(std::find(types.begin(), types.end(), AircraftType{ AircraftKind::Jet, 1 }) - types.begin())] = 1;
		TrafficSimulation run = Gates({ "ual", "ual", "dal" }).Start(scenario);
		REQUIRE(run.CanRun());
		CHECK_THAT(Find(run, "ual").share, WithinAbs(100.0, 0.001));
		Run(run, 60);
		CHECK(run.GetCounts().arrived > 5);
		CHECK(run.GetCounts().departed > 5);
	}

	share = count({ { "dal", 300, {} } });
	CHECK_THAT(share["dal"], WithinAbs(41.0, 7.0));		// As often as ual now
	CHECK_THAT(share["ual"], WithinAbs(41.0, 7.0));
}

TEST_CASE("A run starts with aircraft parked on some of the ramp starts", "[xplane][traffic][airlines]")
{
	const std::vector<std::string> airlines = { "ual", "ual dal", "swa", "dal", "", "ual", "swa aal", "dal", "aal", "ual" };
	Gates field(airlines);
	for (const int share : { 0, 40, 100 })
	{
		CAPTURE(share);
		const TrafficSimulation run = field.Start(Traffic(10, 10, share));
		CHECK(run.GetSteps() == 0);
		REQUIRE(run.GetAircraft().size() == static_cast<size_t>(share) / 10);
		std::set<int> taken;
		for (const TrafficAircraft &aircraft : run.GetAircraft())
		{
			CAPTURE(aircraft.rampStart, aircraft.airline);
			CHECK(aircraft.phase == TrafficPhase::Parked);
			CHECK(aircraft.holdsRampStart);
			CHECK_FALSE(aircraft.departing);
			CHECK(aircraft.choice == RampChoice::Own);
			CHECK(taken.insert(aircraft.rampStart).second);
			CHECK((aircraft.airline.empty() ? airlines[static_cast<size_t>(aircraft.rampStart)].empty() : field.Lists(aircraft.rampStart, aircraft.airline)));
		}
		CHECK(run.GetCounts().arrived == 0);
	}

	SECTION("on other ones with another seed")
	{
		const auto places = [&](const uint32_t seed)
		{
			TrafficScenario scenario = Traffic(10, 10, 40);
			scenario.seed = seed;
			const TrafficSimulation run = field.Start(scenario);
			std::set<int> taken;
			for (const TrafficAircraft &aircraft : run.GetAircraft())
				taken.insert(aircraft.rampStart);
			return taken;
		};
		CHECK(places(1) == places(1));
		CHECK((places(1) != places(2) || places(2) != places(3)));
	}
	SECTION("only of the airlines that fly")
	{
		TrafficScenario scenario = Traffic(10, 10, 100);
		scenario.airlines = { { "ual", 0, {} }, { "aal", 0, {} } };
		std::map<std::string, int> parked = CountParked(field.Start(scenario));
		CHECK(parked["ual"] == 0);
		CHECK(parked["aal"] == 0);
		CHECK(parked["dal"] == 3);		// Its two and the one it shares with ual
		CHECK(parked["swa"] == 2);
		CHECK(parked[""] == 1);
	}
	SECTION("one of two ramp starts that are ways to use one stand")
	{
		field.airport.startups.resize(3);
		AptStartup &second = field.airport.startups[1];
		second.latitude = field.airport.startups[0].latitude;
		second.longitude = field.airport.startups[0].longitude + 0.00005;		// 14 ft (4 m)
		const TrafficSimulation run = field.Start(Traffic(10, 10, 100));
		REQUIRE(run.GetAircraft().size() == 2);
		CHECK(std::ranges::count_if(run.GetAircraft(), [](const TrafficAircraft &aircraft) { return aircraft.rampStart <= 1; }) == 1);
	}
	SECTION("one of two ramp starts back to back without room for both tails")
	{
		field.airport.startups.resize(2);
		AptStartup &second = field.airport.startups[1];
		for (const double apart : { 40.0, 55.0, 90.0 })		// Between their nose wheels
		{
			CAPTURE(apart);
			field.Place(1020.0, 420.0 - apart, second.latitude, second.longitude);
			second.heading = 180.0f;
			const TrafficSimulation run = field.Start(Traffic(10, 10, 100));
			CHECK(run.GetAircraft().size() == (apart > 80.0 ? 2 : 1));
			CHECK(CountThrough(run) == 0);
		}
		// The largest reach 227 ft (69.3 m) behind their nose wheel
		for (const std::string width : { "E", "F" })
		{
			for (const double apart : { 90.0, 120.0, 134.0, 150.0 })
			{
				CAPTURE(width, apart);
				for (AptStartup &ramp : field.airport.startups)
				{
					ramp.widthCode = width;
					ramp.aircraftTypes = "heavy";
				}
				field.Place(1020.0, 420.0 - apart, second.latitude, second.longitude);
				const TrafficSimulation run = field.Start(Traffic(10, 10, 100));
				CHECK(run.GetAircraft().size() == (apart > 140.0 ? 2 : 1));
				CHECK(CountThrough(run) == 0);
			}
		}
	}
	SECTION("they are the first to leave")
	{
		TrafficSimulation run = field.Start(Traffic(0, 12, 100));
		Run(run, 40);
		CHECK(run.GetCounts().departed > 4);
		CHECK(run.GetAircraft().size() + run.GetCounts().departed == 10);
		uint32_t departed = 0;
		for (const TrafficAirline &airline : run.GetAirlines())
			departed += airline.departed;
		CHECK(departed + 1 >= run.GetCounts().departed);
	}
	SECTION("those without a way to a runway stay")
	{
		field.airport.startups.resize(2);
		field.projection.ToGeo({ 5000.0, -5000.0 }, field.airport.startups[1].latitude, field.airport.startups[1].longitude);
		TrafficSimulation run = field.Start(Traffic(0, 12, 100));
		REQUIRE(run.GetAircraft().size() == 2);
		Run(run, 60);
		CHECK(run.GetCounts().departed > 2);		// The other one's gate goes on
		const TrafficAircraft *stays = run.Find(1)->rampStart == 1 ? run.Find(1) : run.Find(2);
		REQUIRE(stays);
		CHECK(stays->rampStart == 1);
		CHECK(stays->phase == TrafficPhase::Parked);
		CHECK_FALSE(stays->departing);
	}
}

TEST_CASE("Aircraft have room at crowded ramp starts", "[xplane][traffic][airlines]")
{
	// A cluster of ramp starts any way around, for every size: often only some of the aircraft one takes have room
	for (uint32_t layout = 1; layout <= 12; ++layout)
	{
		CAPTURE(layout);
		Gates field({});
		uint32_t number = layout * 7919;
		const auto next = [&](const uint32_t below) { number = number * 1664525 + 1013904223; return (number >> 16) % below; };
		for (int i = 0; i < 12; ++i)
		{
			// One after the other: compilers differ in which argument of a call they work out first
			const double east = 1020.0 + next(160);
			const double north = 380.0 + next(120);
			const float heading = static_cast<float>(next(24) * 15);
			AptStartup &ramp = field.Ramp("Stand " + std::to_string(i + 1), east, north, heading, "D");
			ramp.aircraftTypes = "heavy|jets|turboprops|props|fighters";
		}
		CHECK(CountThrough(field.Start(Traffic(10, 10, 100))) == 0);
		TrafficSimulation run = field.Start(Traffic(0, 120));		// New ones, made up where they leave from
		int through = 0;
		for (int i = 0; i < 20 * 60 * 4; ++i)
		{
			run.Step();
			if (i % 40 == 0)
				through = std::max(through, CountThrough(run));
		}
		CHECK(run.GetCounts().departed + run.GetAircraft().size() > 0);
		CHECK(through == 0);
	}
}

TEST_CASE("Aircraft are called by their airline", "[xplane][traffic][airlines]")
{
	const Gates field({ "ual", "dal", "swa", "", "ual" });
	TrafficSimulation run = field.Start(Traffic(20, 20, 100));
	std::map<std::string, uint32_t> callsigns;
	for (int minute = 0; minute < 120; ++minute)
	{
		for (const TrafficAircraft &aircraft : run.GetAircraft())
		{
			const std::string callsign = GetCallsign(aircraft);
			CHECK(callsign == GetCallsign(aircraft.airline, aircraft.id));		// Once it is gone too
			CAPTURE(callsign, aircraft.airline);
			if (aircraft.airline.empty())
			{
				CHECK(callsign.empty());
				continue;
			}
			REQUIRE(callsign.size() > 3);
			CHECK(GetAirlineCodes(callsign.substr(0, 3)) == std::vector<std::string>{ aircraft.airline });
			CHECK(callsign.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ") == 3);
			CHECK(callsign.find_first_not_of("0123456789", 3) == std::string::npos);
			CHECK(callsigns.emplace(callsign, aircraft.id).first->second == aircraft.id);
		}
		Run(run, 1);
	}
	CHECK(callsigns.size() > 10);
}

TEST_CASE("A run knows the airlines of the aircraft it can bring", "[xplane][traffic][airlines]")
{
	Gates field({ "ual", "dal ual", "" });
	field.airport.startups[1].operationType = "cargo";
	const AircraftType jet{ AircraftKind::Jet, 2 };
	const auto has = [](const std::vector<AircraftUse> &uses, const AircraftUse &use) { return std::ranges::count(uses, use) == 1; };
	std::vector<AircraftUse> uses = field.Start(Traffic(10, 10)).GetPossibleAircraft();
	CHECK(uses.size() == 4);
	CHECK(has(uses, { jet, "airline", "ual" }));
	CHECK(has(uses, { jet, "cargo", "ual" }));
	CHECK(has(uses, { jet, "cargo", "dal" }));
	CHECK(has(uses, { jet, "airline", "" }));

	TrafficScenario scenario = Traffic(10, 10);
	scenario.airlines = { { "ual", 0, {} } };
	uses = field.Start(scenario).GetPossibleAircraft();
	CHECK(uses.size() == 2);
	CHECK(has(uses, { jet, "cargo", "dal" }));
}

TEST_CASE("Runs with airlines are the same every time", "[xplane][traffic][airlines]")
{
	const Gates field({ "ual", "ual dal", "swa", "dal", "" });
	const auto run = [&](const TrafficScenario &scenario)
	{
		TrafficSimulation simulation = field.Start(scenario);
		Run(simulation, 30);
		return simulation.GetFingerprint();
	};
	TrafficScenario scenario = Traffic(20, 20, 60);
	const uint64_t first = run(scenario);
	CHECK(run(scenario) == first);
	scenario.airlines = { { "ual", 20, {} } };
	CHECK(run(scenario) != first);
	scenario.airlines.clear();
	scenario.parkedShare = 20;
	CHECK(run(scenario) != first);
}

TEST_CASE("An edit of a ramp start's airlines finds arrivals another one", "[xplane][traffic][airlines]")
{
	Gates field({ "ual", "dal", "ual", "dal" });
	TrafficScenario scenario = Traffic(6, 0, 0, RampOverflow::Wait);
	scenario.airlines = { { "dal", 0, {} } };
	TrafficSimulation run = field.Start(scenario);
	const auto stepTo = [&](const TrafficPhase phase)
	{
		for (int i = 0; i < 3600 * 4 && (run.GetAircraft().empty() || run.GetAircraft()[0].phase != phase); ++i)
			run.Step();
		REQUIRE_FALSE(run.GetAircraft().empty());
		REQUIRE(run.GetAircraft()[0].phase == phase);
		return run.GetAircraft()[0];
	};
	const auto edit = [&](const int rampStart, const std::string &airlines)
	{
		field.airport.startups[static_cast<size_t>(rampStart)].airlines = airlines;
		run.ChangeAirport(field.airport, field.projection);
	};

	SECTION("a way out that was gone for a while")
	{
		field = Gates({ "ual", "dal", "ual", "dal" });
		run = field.Start(Traffic(0, 12, 100));
		REQUIRE(run.GetAircraft().size() == 4);
		const AptAirport whole = field.airport;
		std::erase_if(field.airport.taxiNetwork->edges, [](const AptTaxiEdge &taxiLine) { return taxiLine.name == "B"; });
		run.ChangeAirport(field.airport, field.projection);
		Run(run, 20);
		CHECK(run.GetCounts().departed == 0);
		run.ChangeAirport(whole, field.projection);
		Run(run, 40);
		CHECK(run.GetCounts().departed >= 4);
	}
	for (const TrafficPhase phase : { TrafficPhase::Approach, TrafficPhase::TaxiIn })
	{
		DYNAMIC_SECTION(GetTrafficPhaseName(phase).text)
		{
			const TrafficAircraft before = stepTo(phase);
			REQUIRE(field.Lists(before.rampStart, "ual"));
			edit(before.rampStart, "dal");
			REQUIRE(run.Find(before.id));
			const int now = run.Find(before.id)->rampStart;
			CHECK(now != before.rampStart);
			CHECK(field.Lists(now, "ual"));
			for (int i = 0; i < 1200 * 4 && run.Find(before.id)->phase != TrafficPhase::Parked; ++i)
				run.Step();
			CHECK(run.Find(before.id)->phase == TrafficPhase::Parked);
			CHECK(field.Lists(run.Find(before.id)->rampStart, "ual"));
		}
	}
	SECTION("one that changes nothing for it")
	{
		const TrafficAircraft before = stepTo(TrafficPhase::TaxiIn);
		edit(before.rampStart, "dal ual");
		CHECK(run.Find(before.id)->rampStart == before.rampStart);
		CHECK(run.Find(before.id)->phase == TrafficPhase::TaxiIn);
	}
	SECTION("one that is parked goes")
	{
		const TrafficAircraft before = stepTo(TrafficPhase::Parked);
		edit(before.rampStart, "ual swa");
		CHECK(run.Find(before.id) != nullptr);
		edit(before.rampStart, "swa");
		CHECK(run.Find(before.id) == nullptr);
	}
}

TEST_CASE("Runs with airlines cope with any edits of them", "[xplane][traffic][airlines]")
{
	Gates field({ "ual", "ual dal", "swa", "dal", "", "ual" });
	static constexpr const char *EDITS[] = { "", "ual", "dal", "swa ual", "aal", "UAL dal" };
	for (const RampOverflow overflow : { RampOverflow::Wait, RampOverflow::Unlisted, RampOverflow::Any })
	{
		TrafficSimulation run = field.Start(Traffic(30, 30, 50, overflow));
		uint32_t random = 7;
		for (int i = 0; i < 60; ++i)
		{
			Run(run, 2);
			random = random * 1103515245u + 12345u;
			field.airport.startups[(random >> 16) % field.airport.startups.size()].airlines = EDITS[(random >> 20) % std::size(EDITS)];
			run.ChangeAirport(field.airport, field.projection);
			std::set<int> taken;
			for (const TrafficAircraft &aircraft : run.GetAircraft())
			{
				if (!aircraft.holdsRampStart)
					continue;
				CAPTURE(i, aircraft.id, aircraft.airline, aircraft.rampStart);
				REQUIRE(aircraft.rampStart >= 0);
				CHECK(taken.insert(aircraft.rampStart).second);
				if (aircraft.choice == RampChoice::Own && !aircraft.airline.empty() && !aircraft.departing)
					CHECK(field.Lists(aircraft.rampStart, aircraft.airline));
			}
		}
		CHECK(run.GetCounts().arrived > 10);
		CHECK(run.GetCounts().departed > 10);
	}
}

// -------------------------------------------------------
