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
 * TerrainOverlayTests.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include <catch2/catch_all.hpp>
#include <SceneryEditorX/renderer/terrain_overlay.h>
#include <SceneryEditorX/utils/float_chars.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

using namespace SceneryEditorX;
using Catch::Matchers::WithinAbs;

namespace
{
	using Rgb = std::array<double, 3>;

	/** @brief Linear light of a color as shown on screen. */
	Rgb ToLinear(const TerrainOverlayColor &color)
	{
		const auto decode = [](const double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
		return { decode(color.r), decode(color.g), decode(color.b) };
	}

	double Luminance(const TerrainOverlayColor &color)
	{
		const Rgb c = ToLinear(color);
		return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
	}

	/** @brief The contrast ratio of two luminances (WCAG 2): 1 equal, 21 black on white. */
	double Contrast(const double a, const double b)
	{
		return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
	}

	/**
	 * @brief How linear RGB looks without one kind of cone, on linear RGB (Machado, Oliveira and Fernandes 2009, severity 1);
	 * the first is ordinary color vision.
	 */
	constexpr std::array<std::array<double, 9>, 4> VISIONS{ {
		{ 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0 },
		{ 0.152286, 1.052583, -0.204868, 0.114503, 0.786281, 0.099216, -0.003882, -0.048116, 1.051998 },	// Protanopia
		{ 0.367322, 0.860646, -0.227968, 0.280085, 0.672501, 0.047413, -0.011820, 0.042940, 0.968881 },	// Deuteranopia
		{ 1.255528, -0.076749, -0.178779, -0.078411, 0.930809, 0.147602, 0.004733, 0.691367, 0.303900 },	// Tritanopia
	} };

	/** @brief How different two colors look (distance in Oklab) to the kind of color vision they are least different for. */
	double LeastDifference(const TerrainOverlayColor &a, const TerrainOverlayColor &b)
	{
		const auto oklab = [](const Rgb &linear, const std::array<double, 9> &vision)
		{
			Rgb c{};
			for (size_t i = 0; i < 3; ++i)
				c[i] = std::clamp(vision[i * 3] * linear[0] + vision[i * 3 + 1] * linear[1] + vision[i * 3 + 2] * linear[2], 0.0, 1.0);
			const double l = std::cbrt(0.4122214708 * c[0] + 0.5363325363 * c[1] + 0.0514459929 * c[2]);
			const double m = std::cbrt(0.2119034982 * c[0] + 0.6806995451 * c[1] + 0.1073969566 * c[2]);
			const double s = std::cbrt(0.0883024619 * c[0] + 0.2817188376 * c[1] + 0.6299787005 * c[2]);
			return Rgb{ 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
				0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s };
		};
		double least = std::numeric_limits<double>::max();
		for (const std::array<double, 9> &vision : VISIONS)
		{
			const Rgb p = oklab(ToLinear(a), vision);
			const Rgb q = oklab(ToLinear(b), vision);
			least = std::min(least, std::hypot(p[0] - q[0], p[1] - q[1], p[2] - q[2]));
		}
		return least;
	}

	/** @brief Settings with contours only. */
	TerrainOverlaySettings Contours(const float feet, const int indexEvery, const double datumElevationM)
	{
		TerrainOverlaySettings settings;
		settings.contours = true;
		settings.contourFeet = feet;
		settings.contourIndexEvery = indexEvery;
		settings.datumElevationM = datumElevationM;
		return settings;
	}

	constexpr float SLOPING = 0.05f;	// A slope well above what counts as level ground

	/**
	 * @brief A shader's text with line endings of one character, looked for from the working folder, else from this source
	 * file's place in the tree (source/Tests/environment_tests). Empty when it isn't there.
	 */
	std::string ReadShader(const char *name)
	{
		const std::filesystem::path relative = std::filesystem::path("resources/shaders") / name;
		std::filesystem::path path = relative;
		for (int up = 0; up < 4 && !std::filesystem::exists(path); ++up)
			path = std::filesystem::path("..") / path;
		if (!std::filesystem::exists(path))
			path = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path() / relative;
		std::ifstream file(path, std::ios::binary);
		std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		std::erase(text, '\r');
		return text;
	}

	/** @brief Every number of a piece of shader text, in order, leaving out digits that belong to names (float3). */
	std::vector<float> ReadNumbers(const std::string_view text)
	{
		std::vector<float> numbers;
		for (size_t at = 0; at < text.size();)
		{
			const bool inName = at > 0 && (std::isalnum(static_cast<unsigned char>(text[at - 1])) || text[at - 1] == '_');
			float number = 0.0f;
			if (!inName && std::isdigit(static_cast<unsigned char>(text[at])))
			{
				const auto [end, error] = Utils::FloatChars::FromChars(text.data() + at, text.data() + text.size(), number);
				if (error == std::errc{})
				{
					numbers.push_back(number);
					at = static_cast<size_t>(end - text.data());
					continue;
				}
			}
			++at;
		}
		return numbers;
	}

	/** @brief The numbers of colors, one channel after the other. */
	std::vector<float> Flatten(const std::span<const TerrainOverlayColor> colors)
	{
		std::vector<float> numbers;
		for (const TerrainOverlayColor &color : colors)
			numbers.insert(numbers.end(), { color.r, color.g, color.b });
		return numbers;
	}
}

TEST_CASE("Terrain overlay: nothing is drawn until something is switched on", "[environment][terrain-overlay]")
{
	const TerrainOverlaySettings off;
	CHECK_FALSE(off.IsAny());
	CHECK(MakeTerrainOverlayConstants(off)[0] == 0.0f);

	// Each switch by itself is enough, and has a bit of its own
	const std::array<bool TerrainOverlaySettings::*, 7> switches{ &TerrainOverlaySettings::contours, &TerrainOverlaySettings::wireframe,
		&TerrainOverlaySettings::elevation, &TerrainOverlaySettings::slope, &TerrainOverlaySettings::landClasses, &TerrainOverlaySettings::waterDepth,
		&TerrainOverlaySettings::changes };
	uint32_t all = 0;
	for (const auto member : switches)
	{
		TerrainOverlaySettings settings;
		settings.*member = true;
		CHECK(settings.IsAny());
		CHECK_FALSE(settings == off);
		const uint32_t bit = static_cast<uint32_t>(MakeTerrainOverlayConstants(settings)[0]);
		CHECK(bit != 0);
		CHECK((bit & (bit - 1)) == 0);
		CHECK((all & bit) == 0);
		all |= bit;
	}
	CHECK(all == 127);

	// What isn't a switch changes nothing on its own
	TerrainOverlaySettings capture;
	capture.inCaptures = true;
	CHECK_FALSE(capture.IsAny());
}

TEST_CASE("Terrain overlay: ramps", "[environment][terrain-overlay]")
{
	// The ends, the stops at equal steps, and halfway between two stops
	CHECK(GetElevationColor(0.0f) == TERRAIN_OVERLAY_ELEVATION_RAMP.front());
	CHECK(GetElevationColor(1.0f) == TERRAIN_OVERLAY_ELEVATION_RAMP.back());
	CHECK(GetSlopeColor(0.5f) == TERRAIN_OVERLAY_SLOPE_RAMP[1]);
	CHECK(GetWaterDepthColor(0.5f) == TERRAIN_OVERLAY_WATER_RAMP[1]);
	const TerrainOverlayColor between = GetElevationColor(0.3f);
	CHECK_THAT(between.r, WithinAbs((TERRAIN_OVERLAY_ELEVATION_RAMP[1].r + TERRAIN_OVERLAY_ELEVATION_RAMP[2].r) / 2.0, 1.0e-5));
	CHECK_THAT(between.g, WithinAbs((TERRAIN_OVERLAY_ELEVATION_RAMP[1].g + TERRAIN_OVERLAY_ELEVATION_RAMP[2].g) / 2.0, 1.0e-5));
	CHECK_THAT(between.b, WithinAbs((TERRAIN_OVERLAY_ELEVATION_RAMP[1].b + TERRAIN_OVERLAY_ELEVATION_RAMP[2].b) / 2.0, 1.0e-5));

	// Beyond the ends they keep their last color, and no number at all doesn't read outside the stops
	CHECK(GetElevationColor(-5.0f) == TERRAIN_OVERLAY_ELEVATION_RAMP.front());
	CHECK(GetElevationColor(7.0f) == TERRAIN_OVERLAY_ELEVATION_RAMP.back());
	CHECK(GetElevationColor(std::numeric_limits<float>::infinity()) == TERRAIN_OVERLAY_ELEVATION_RAMP.back());
	CHECK(GetElevationColor(std::numeric_limits<float>::quiet_NaN()) == TERRAIN_OVERLAY_ELEVATION_RAMP.front());

	// Change: blue for lowered, orange for raised ground, the lightest of each for the smallest change
	CHECK(GetChangeColor(0.0f) == TERRAIN_OVERLAY_LOWERED_RAMP.back());
	CHECK(GetChangeColor(1.0f) == TERRAIN_OVERLAY_RAISED_RAMP.back());
	CHECK(GetChangeColor(0.5f) == TERRAIN_OVERLAY_RAISED_RAMP.front());
	const TerrainOverlayColor slightlyLower = GetChangeColor(0.499f);
	CHECK(slightlyLower.b > slightlyLower.r);
	CHECK(GetChangeColor(0.501f).r > GetChangeColor(0.501f).b);
}

TEST_CASE("Terrain overlay: colors are told apart by every kind of color vision", "[environment][terrain-overlay]")
{
	// 0.02 in Oklab is about the least anyone sees side by side; neighbors in a ramp keep several times that, its ends more
	const auto checkRamp = [](const char *name, const std::span<const TerrainOverlayColor> ramp)
	{
		INFO(name);
		for (size_t i = 0; i + 1 < ramp.size(); ++i)
		{
			INFO("stops " << i << " and " << i + 1);
			CHECK(LeastDifference(ramp[i], ramp[i + 1]) > 0.08);
		}
		CHECK(LeastDifference(ramp.front(), ramp.back()) > 0.2);
	};
	checkRamp("elevation", TERRAIN_OVERLAY_ELEVATION_RAMP);
	checkRamp("slope", TERRAIN_OVERLAY_SLOPE_RAMP);
	checkRamp("water depth", TERRAIN_OVERLAY_WATER_RAMP);
	checkRamp("lowered", TERRAIN_OVERLAY_LOWERED_RAMP);
	checkRamp("raised", TERRAIN_OVERLAY_RAISED_RAMP);

	// Raised and lowered by the same amount never look alike
	for (int i = 1; i <= 100; ++i)
	{
		const float change = static_cast<float>(i) / 200.0f;
		INFO("change " << change);
		CHECK(LeastDifference(GetChangeColor(0.5f - change), GetChangeColor(0.5f + change)) > 0.08);
	}

	// The order of a ramp shows in its brightness alone
	for (size_t i = 0; i + 1 < TERRAIN_OVERLAY_ELEVATION_RAMP.size(); ++i)
		CHECK(Luminance(TERRAIN_OVERLAY_ELEVATION_RAMP[i]) < Luminance(TERRAIN_OVERLAY_ELEVATION_RAMP[i + 1]));
	for (size_t i = 0; i + 1 < TERRAIN_OVERLAY_WATER_RAMP.size(); ++i)
	{
		CHECK(Luminance(TERRAIN_OVERLAY_WATER_RAMP[i]) > Luminance(TERRAIN_OVERLAY_WATER_RAMP[i + 1]));
		CHECK(Luminance(TERRAIN_OVERLAY_LOWERED_RAMP[i]) > Luminance(TERRAIN_OVERLAY_LOWERED_RAMP[i + 1]));
		CHECK(Luminance(TERRAIN_OVERLAY_RAISED_RAMP[i]) > Luminance(TERRAIN_OVERLAY_RAISED_RAMP[i + 1]));
	}

	// Lines read on ground of any brightness: the core or its edge stands out from it, and they do from each other
	for (int i = 0; i <= 100; ++i)
	{
		const double ground = static_cast<double>(i) / 100.0;
		INFO("ground luminance " << ground);
		CHECK(std::max(Contrast(ground, Luminance(TERRAIN_OVERLAY_CONTOUR_COLOR)), Contrast(ground, Luminance(TERRAIN_OVERLAY_CONTOUR_EDGE_COLOR))) > 3.0);
		CHECK(std::max(Contrast(ground, Luminance(TERRAIN_OVERLAY_WIRE_COLOR)), Contrast(ground, Luminance(TERRAIN_OVERLAY_WIRE_EDGE_COLOR))) > 3.0);
	}
}

TEST_CASE("Terrain overlay: land class colors in a vertex", "[environment][terrain-overlay]")
{
	CHECK(PackColor(0, 0, 0) == 0.0f);
	CHECK(PackColor(1, 2, 3) == 1.0f * 65536.0f + 2.0f * 256.0f + 3.0f);
	CHECK(PackColor(255, 255, 255) == 16777215.0f);

	// Exact both ways for every value of a channel next to the extremes of the others
	bool same = true;
	for (int value = 0; value < 256; ++value)
	{
		for (const int other : { 0, 1, 254, 255 })
		{
			const auto v = static_cast<uint8_t>(value);
			const auto o = static_cast<uint8_t>(other);
			const float shown = static_cast<float>(value) / 255.0f;
			const float rest = static_cast<float>(other) / 255.0f;
			same &= UnpackColor(PackColor(v, o, o)) == TerrainOverlayColor{ shown, rest, rest };
			same &= UnpackColor(PackColor(o, v, o)) == TerrainOverlayColor{ rest, shown, rest };
			same &= UnpackColor(PackColor(o, o, v)) == TerrainOverlayColor{ rest, rest, shown };
		}
	}
	CHECK(same);

	// What PackColor never makes: a triangle without a class (negative), too much, no number
	CHECK(UnpackColor(-1.0f) == TerrainOverlayColor{});
	CHECK(UnpackColor(1.0e9f) == TerrainOverlayColor{ 1.0f, 1.0f, 1.0f });
	CHECK(UnpackColor(std::numeric_limits<float>::quiet_NaN()) == TerrainOverlayColor{});
}

TEST_CASE("Terrain overlay: shader constants", "[environment][terrain-overlay]")
{
	TerrainOverlaySettings settings;
	settings.contours = true;
	settings.elevation = true;
	settings.contourFeet = 20.0f;
	settings.contourIndexEvery = 4;
	settings.elevationLowFeet = 5000.0f;
	settings.elevationHighFeet = 6000.0f;
	settings.slopeHighDegrees = 20.0f;
	settings.waterDeepFeet = 50.0f;
	settings.changeFeet = 5.0f;
	settings.opacity = 0.5f;
	settings.datumElevationM = 5434.0 * 0.3048;		// 5,434 ft: 14 ft above the contour at 5,420, 34 above the index contour at 5,400
	const TerrainOverlayConstants constants = MakeTerrainOverlayConstants(settings);
	CHECK(constants[0] == static_cast<float>(TERRAIN_OVERLAY_CONTOURS | TERRAIN_OVERLAY_ELEVATION));
	CHECK(constants[1] == 20.0f);
	CHECK(constants[2] == 4.0f);
	CHECK(constants[3] == 0.5f);
	CHECK_THAT(constants[4], WithinAbs(74.0, 1.0e-4));		// Index contours every 80 ft: the last one below the datum is 5,360
	CHECK_THAT(constants[5], WithinAbs(-434.0, 1.0e-3));
	CHECK_THAT(constants[6], WithinAbs(1.0 / 1000.0, 1.0e-9));
	CHECK_THAT(constants[7], WithinAbs(1.0 / 20.0, 1.0e-7));
	CHECK_THAT(constants[8] * 50.0 * 0.3048, WithinAbs(1.0, 1.0e-6));
	CHECK_THAT(constants[9] * 5.0 * 0.3048, WithinAbs(1.0, 1.0e-6));
	CHECK(constants[10] == 0.0f);
	CHECK(constants[11] == 0.0f);

	// Settings nothing can be drawn with never reach the shader
	constexpr float nan = std::numeric_limits<float>::quiet_NaN();
	constexpr float infinity = std::numeric_limits<float>::infinity();
	for (const float bad : { nan, infinity, -infinity, 0.0f, -10.0f, 1.0e30f })
	{
		INFO("value " << bad);
		TerrainOverlaySettings hostile;
		hostile.contours = hostile.elevation = hostile.slope = hostile.waterDepth = hostile.changes = true;
		hostile.contourFeet = bad;
		hostile.elevationLowFeet = bad;
		hostile.elevationHighFeet = bad;
		hostile.slopeHighDegrees = bad;
		hostile.waterDeepFeet = bad;
		hostile.changeFeet = bad;
		hostile.opacity = bad;
		hostile.datumElevationM = bad;
		const TerrainOverlayConstants made = MakeTerrainOverlayConstants(hostile);
		CHECK(std::ranges::all_of(made, [](const float value) { return std::isfinite(value); }));
		CHECK((made[3] >= 0.0f && made[3] <= 1.0f));
		CHECK((made[6] > 0.0f && made[7] > 0.0f && made[8] > 0.0f && made[9] > 0.0f));
	}

	// No height between contours: no contours, and the rest is still drawn
	for (const float none : { 0.0f, -10.0f, nan })
	{
		TerrainOverlaySettings flat = settings;
		flat.contourFeet = none;
		CHECK(MakeTerrainOverlayConstants(flat)[0] == static_cast<float>(TERRAIN_OVERLAY_ELEVATION));
	}

	// A range upside down is a step at its low end, not a ramp that runs backwards
	settings.elevationHighFeet = 4000.0f;
	CHECK(MakeTerrainOverlayConstants(settings)[6] >= 1.0f);
}

TEST_CASE("Terrain overlay: contours run at even heights above sea level whatever the datum", "[environment][terrain-overlay]")
{
	// Airports from below sea level to 14,500 ft; the shader gets a height above the datum, in a float
	for (const double datumM : { -3.4, 0.0, 2.7, 101.33, 1655.3, 4061.5 })
	{
		for (const float interval : { 1.0f, 2.5f, 10.0f, 100.0f })
		{
			for (const int every : { 5, 4, 1 })
			{
				const TerrainOverlayConstants constants = MakeTerrainOverlayConstants(Contours(interval, every, datumM));
				const double datumFeet = datumM / 0.3048;
				const int nearest = static_cast<int>(std::floor(datumFeet / interval));
				for (int number = nearest - 11; number <= nearest + 11; ++number)
				{
					INFO("datum " << datumM << " m, every " << interval << " ft, contour " << number << ", index every " << every);
					const double contour = number * static_cast<double>(interval);
					const float perPixel = interval / 40.0f;	// Contours 40 pixels apart
					const auto at = [&](const double pixels)
					{
						return GetTerrainOverlayContour(constants, static_cast<float>(contour - datumFeet + pixels * perPixel), perPixel, SLOPING);
					};
					CHECK(at(0.0).core == 1.0f);
					CHECK(at(20.0).core == 0.0f);
					CHECK(at(20.0).edge == 0.0f);

					// 1.4 pixels to the side only an index contour still shows its core
					const bool index = number % every == 0;
					CHECK((at(1.4).core > 0.0f) == index);
					CHECK((at(-1.4).core > 0.0f) == index);
					CHECK(at(1.4).edge > 0.0f);
				}
			}
		}
	}

	// Without index contours all are alike
	const TerrainOverlayConstants plain = MakeTerrainOverlayConstants(Contours(10.0f, 0, 0.0));
	for (int number = -10; number <= 10; ++number)
		CHECK(GetTerrainOverlayContour(plain, static_cast<float>(number) * 10.0f + 0.35f, 0.25f, SLOPING).core == 0.0f);
}

TEST_CASE("Terrain overlay: contours keep their width and fade where they crowd", "[environment][terrain-overlay]")
{
	const TerrainOverlayConstants constants = MakeTerrainOverlayConstants(Contours(10.0f, 5, 0.0));

	// From a steep slope close by to a gentle one far off, a line covers the same pixels (contour 10 is a plain one)
	for (const float perPixel : { 0.001f, 0.01f, 0.1f, 0.5f, 1.0f })
	{
		INFO(perPixel << " ft per pixel");
		CHECK_THAT(GetTerrainOverlayContour(constants, 10.0f + 0.75f * perPixel, perPixel, SLOPING).core, WithinAbs(0.5, 0.01));
		CHECK_THAT(GetTerrainOverlayContour(constants, 50.0f + 1.5f * perPixel, perPixel, SLOPING).core, WithinAbs(0.5, 0.01));
	}

	// Closer than 4 pixels plain contours are gone while the index contours, five times as far apart, are there in full
	const float crowded = 10.0f / 3.0f;
	CHECK(GetTerrainOverlayContour(constants, 10.0f, crowded, SLOPING).core == 0.0f);
	CHECK(GetTerrainOverlayContour(constants, 10.0f, crowded, SLOPING).edge == 0.0f);
	CHECK(GetTerrainOverlayContour(constants, 50.0f, crowded, SLOPING).core == 1.0f);

	// In between they fade steadily, and far enough away the index contours go as well: nothing ever fills up
	float last = 1.0f;
	for (const float spacing : { 10.0f, 8.0f, 6.0f, 5.0f, 4.0f })
	{
		const float core = GetTerrainOverlayContour(constants, 10.0f, 10.0f / spacing, SLOPING).core;
		INFO("spacing " << spacing);
		CHECK((spacing == 10.0f ? core == 1.0f : core < last));
		last = core;
	}
	CHECK(GetTerrainOverlayContour(constants, 50.0f, 50.0f / 3.9f, SLOPING).core == 0.0f);
}

TEST_CASE("Terrain overlay: level ground at a contour's height stays clear", "[environment][terrain-overlay]")
{
	const TerrainOverlayConstants constants = MakeTerrainOverlayConstants(Contours(10.0f, 5, 0.0));

	// A field leveled at exactly 50 ft: its height doesn't change from pixel to pixel, or by a float's rounding only
	for (const float perPixel : { 0.0f, 1.0e-7f, 4.0e-6f })
	{
		CHECK(GetTerrainOverlayContour(constants, 50.0f, perPixel, 0.0f).core == 0.0f);
		CHECK(GetTerrainOverlayContour(constants, 50.0f, perPixel, 0.0f).edge == 0.0f);
	}

	// Level against the sea, its triangles are chords of the earth's curve: 400 ft (122 m) ones slope 1 in 100,000 at their ends
	const float chord = 122.0f / 2.0f / TERRAIN_OVERLAY_EARTH_RADIUS;
	CHECK(GetTerrainOverlayContour(constants, 50.0f, 0.001f, chord).core == 0.0f);

	// A runway sloping 1 ft in 1,000 has its contours
	CHECK(GetTerrainOverlayContour(constants, 50.0f, 0.001f, 0.001f).core == 1.0f);
}

TEST_CASE("Terrain overlay: drawn over pavement, hidden by what stands on the ground", "[environment][terrain-overlay]")
{
	// A camera over flat ground looks at it from every angle between straight down and 1 in 100. facing is the sine of
	// that angle; something h above the ground is met h / facing before it.
	for (const float feet : { 10.0f, 100.0f, 1000.0f, 5280.0f, 26400.0f })
	{
		for (const float facing : { 1.0f, 0.5f, 0.1f, 0.03f, 0.01f })
		{
			INFO(feet << " ft away, facing " << facing);
			const float distance = feet * 0.3048f;
			const float allowed = GetTerrainOverlayAllowance(distance, facing, false);

			// The topmost surface layer: 6 cm above the terrain, drawn nearer by its rank (up to 0.05 % of the distance)
			CHECK(0.06f / facing + 0.0005f * distance < allowed);

			// Seen from the side, the overlay climbs a wall by less than 7 in within 1,000 ft and at angles below 1 in 4
			if (feet <= 1000.0f && facing <= 0.25f)
				CHECK(allowed * facing < 7.0f / 12.0f * 0.3048f);

			// A 10 ft building hides it a mile away from any angle
			if (feet <= 5280.0f)
				CHECK(10.0f * 0.3048f / facing > allowed);

			// Waves: a crest 5 ft above the still water is no obstacle, a boat (not water in the scene) is
			CHECK(5.0f * 0.3048f / facing < GetTerrainOverlayAllowance(distance, facing, true));

			// The far side of a ridge doesn't show through it
			CHECK(GetTerrainOverlayAllowance(distance, -facing, false) < 0.25f * allowed);
			CHECK(GetTerrainOverlayAllowance(distance, -facing, true) == GetTerrainOverlayAllowance(distance, -facing, false));
		}
	}

	// Edge on, where facing is nothing, the allowance stays finite and that of ground seen from below
	CHECK(GetTerrainOverlayAllowance(100.0f, 0.0f, false) == GetTerrainOverlayAllowance(100.0f, -1.0f, false));
	CHECK(GetTerrainOverlayAllowance(100.0f, 1.0e-9f, false) == GetTerrainOverlayAllowance(100.0f, TERRAIN_OVERLAY_LEAST_FACING, false));
}

TEST_CASE("Terrain overlay: the shader matches terrain_overlay.h", "[environment][terrain-overlay]")
{
	// The shader can't run here: what it repeats from the header is compared as written, so a change to one side fails
	// until the other follows. Not finding the shader fails as well, so the check can't go quiet.
	const std::string text = ReadShader("terrain_overlay.slang");
	INFO("resources/shaders/terrain_overlay.slang, from the working folder or the source tree");
	REQUIRE_FALSE(text.empty());

	// Every `static const TYPE NAME = value;`: the numbers of its value by name
	std::map<std::string, std::vector<float>> constants;
	const std::string prefix = "static const ";
	for (size_t at = text.find(prefix); at != std::string::npos; at = text.find(prefix, at + 1))
	{
		const size_t name = text.find(' ', at + prefix.size()) + 1;
		const size_t nameEnd = text.find_first_of(" [", name);
		const size_t equals = text.find('=', name);
		const size_t semicolon = text.find(';', name);
		REQUIRE(equals < semicolon);
		constants[text.substr(name, nameEnd - name)] = ReadNumbers(std::string_view(text).substr(equals, semicolon - equals));
	}

	std::map<std::string, std::vector<float>> expected;
	const auto number = [&](const char *name, const auto value) { expected[name] = { static_cast<float>(value) }; };
	const auto colors = [&](const char *name, const std::span<const TerrainOverlayColor> values) { expected[name] = Flatten(values); };
	number("TERRAIN_OVERLAY_CONTOURS", TERRAIN_OVERLAY_CONTOURS);
	number("TERRAIN_OVERLAY_WIREFRAME", TERRAIN_OVERLAY_WIREFRAME);
	number("TERRAIN_OVERLAY_ELEVATION", TERRAIN_OVERLAY_ELEVATION);
	number("TERRAIN_OVERLAY_SLOPE", TERRAIN_OVERLAY_SLOPE);
	number("TERRAIN_OVERLAY_LAND_CLASSES", TERRAIN_OVERLAY_LAND_CLASSES);
	number("TERRAIN_OVERLAY_WATER_DEPTH", TERRAIN_OVERLAY_WATER_DEPTH);
	number("TERRAIN_OVERLAY_CHANGES", TERRAIN_OVERLAY_CHANGES);
	number("TERRAIN_OVERLAY_METERS_PER_FOOT", TERRAIN_OVERLAY_METERS_PER_FOOT);
	number("TERRAIN_OVERLAY_EARTH_RADIUS", TERRAIN_OVERLAY_EARTH_RADIUS);
	number("TERRAIN_OVERLAY_LEAST_CHANGE", TERRAIN_OVERLAY_LEAST_CHANGE);
	number("TERRAIN_OVERLAY_CONTOUR_HALF_WIDTH", TERRAIN_OVERLAY_CONTOUR_HALF_WIDTH);
	number("TERRAIN_OVERLAY_INDEX_HALF_WIDTH", TERRAIN_OVERLAY_INDEX_HALF_WIDTH);
	number("TERRAIN_OVERLAY_WIRE_HALF_WIDTH", TERRAIN_OVERLAY_WIRE_HALF_WIDTH);
	number("TERRAIN_OVERLAY_LINE_EDGE", TERRAIN_OVERLAY_LINE_EDGE);
	number("TERRAIN_OVERLAY_FADE_GONE", TERRAIN_OVERLAY_FADE_GONE);
	number("TERRAIN_OVERLAY_FADE_FULL", TERRAIN_OVERLAY_FADE_FULL);
	number("TERRAIN_OVERLAY_LEVEL_GONE", TERRAIN_OVERLAY_LEVEL_GONE);
	number("TERRAIN_OVERLAY_LEVEL_FULL", TERRAIN_OVERLAY_LEVEL_FULL);
	number("TERRAIN_OVERLAY_CONTOUR_OPACITY", TERRAIN_OVERLAY_CONTOUR_OPACITY);
	number("TERRAIN_OVERLAY_CONTOUR_EDGE_OPACITY", TERRAIN_OVERLAY_CONTOUR_EDGE_OPACITY);
	number("TERRAIN_OVERLAY_WIRE_OPACITY", TERRAIN_OVERLAY_WIRE_OPACITY);
	number("TERRAIN_OVERLAY_WIRE_EDGE_OPACITY", TERRAIN_OVERLAY_WIRE_EDGE_OPACITY);
	number("TERRAIN_OVERLAY_BASE_FEET", TERRAIN_OVERLAY_BASE_FEET);
	number("TERRAIN_OVERLAY_DISTANCE_SHARE", TERRAIN_OVERLAY_DISTANCE_SHARE);
	number("TERRAIN_OVERLAY_CLEARANCE_FEET", TERRAIN_OVERLAY_CLEARANCE_FEET);
	number("TERRAIN_OVERLAY_WATER_CLEARANCE_FEET", TERRAIN_OVERLAY_WATER_CLEARANCE_FEET);
	number("TERRAIN_OVERLAY_LEAST_FACING", TERRAIN_OVERLAY_LEAST_FACING);
	number("TERRAIN_OVERLAY_BACK_FEET", TERRAIN_OVERLAY_BACK_FEET);
	number("TERRAIN_OVERLAY_BACK_DISTANCE_SHARE", TERRAIN_OVERLAY_BACK_DISTANCE_SHARE);
	colors("TERRAIN_OVERLAY_CONTOUR_COLOR", { &TERRAIN_OVERLAY_CONTOUR_COLOR, 1 });
	colors("TERRAIN_OVERLAY_CONTOUR_EDGE_COLOR", { &TERRAIN_OVERLAY_CONTOUR_EDGE_COLOR, 1 });
	colors("TERRAIN_OVERLAY_WIRE_COLOR", { &TERRAIN_OVERLAY_WIRE_COLOR, 1 });
	colors("TERRAIN_OVERLAY_WIRE_EDGE_COLOR", { &TERRAIN_OVERLAY_WIRE_EDGE_COLOR, 1 });
	colors("TERRAIN_OVERLAY_ELEVATION_RAMP", TERRAIN_OVERLAY_ELEVATION_RAMP);
	colors("TERRAIN_OVERLAY_SLOPE_RAMP", TERRAIN_OVERLAY_SLOPE_RAMP);
	colors("TERRAIN_OVERLAY_WATER_RAMP", TERRAIN_OVERLAY_WATER_RAMP);
	colors("TERRAIN_OVERLAY_LOWERED_RAMP", TERRAIN_OVERLAY_LOWERED_RAMP);
	colors("TERRAIN_OVERLAY_RAISED_RAMP", TERRAIN_OVERLAY_RAISED_RAMP);
	for (const auto &[name, values] : expected)
	{
		INFO(name);
		CHECK(constants[name] == values);
	}
	CHECK(constants.size() == expected.size());		// Nothing in the shader the header doesn't have

	// The constants' places, as MakeTerrainOverlayConstants() fills them: v[4 * row + column] is values[row].column
	const auto has = [&text](const char *line)
	{
		INFO(line);
		CHECK(text.find(line) != std::string::npos);
	};
	has("const uint switches = uint(buffer_pass.values[0].x + 0.5);");
	has("const float interval = buffer_pass.values[0].y;");
	has("const float every = buffer_pass.values[0].z;");
	has("const float opacity = buffer_pass.values[0].w;");
	has("const float level = (height_feet + buffer_pass.values[1].x) / interval;");
	has("(height_feet - buffer_pass.values[1].y) * buffer_pass.values[1].z)");
	has("degrees(atan2(length(input.normal.xz), input.normal.y)) * buffer_pass.values[1].w)");
	has("input.values.y * buffer_pass.values[2].x)");
	has("input.values.x * buffer_pass.values[2].y;");

	// GetRampColor, GetChangeColor and UnpackColor
	has("const float place = saturate(value) * float(N - 1);");
	has("const int first = min(int(place), N - 2);");
	has("return lerp(stops[first], stops[first + 1], place - float(first));");
	has("change < 0.0 ? ramp_color(TERRAIN_OVERLAY_LOWERED_RAMP, -change) : ramp_color(TERRAIN_OVERLAY_RAISED_RAMP, change)");
	has("float3(packed >> 16, (packed >> 8) & 255, packed & 255) / 255.0");

	// GetTerrainOverlayLine and GetTerrainOverlayContour
	has("saturate((spacing_pixels - TERRAIN_OVERLAY_FADE_GONE) / (TERRAIN_OVERLAY_FADE_FULL - TERRAIN_OVERLAY_FADE_GONE));");
	has("return saturate(half_width + float2(0.0, TERRAIN_OVERLAY_LINE_EDGE) + 0.5 - distance_pixels) * strength;");
	has("const float nearest = round(level);");
	has("const float per_pixel = max(feet_per_pixel, 1.0e-6);");
	has("const bool index = every > 0.0 && abs(nearest / every - round(nearest / every)) * every < 0.5;");
	has("line_strength(abs(level - nearest) * interval / per_pixel,");
	has("index ? TERRAIN_OVERLAY_INDEX_HALF_WIDTH : TERRAIN_OVERLAY_CONTOUR_HALF_WIDTH, interval * (index ? every : 1.0) / per_pixel);");
	has("return strength * saturate((slope - TERRAIN_OVERLAY_LEVEL_GONE) / (TERRAIN_OVERLAY_LEVEL_FULL - TERRAIN_OVERLAY_LEVEL_GONE));");

	// GetTerrainOverlayAllowance
	has("if (facing <= 0.0)");
	has("return TERRAIN_OVERLAY_BACK_FEET * TERRAIN_OVERLAY_METERS_PER_FOOT + TERRAIN_OVERLAY_BACK_DISTANCE_SHARE * distance;");
	has("(water ? TERRAIN_OVERLAY_WATER_CLEARANCE_FEET : TERRAIN_OVERLAY_CLEARANCE_FEET) / max(facing, TERRAIN_OVERLAY_LEAST_FACING);");
	has("return (TERRAIN_OVERLAY_BASE_FEET + clearance) * TERRAIN_OVERLAY_METERS_PER_FOOT + TERRAIN_OVERLAY_DISTANCE_SHARE * distance;");

	// The derivatives come before the first branch of the pixel shader, where they'd no longer be defined
	const size_t pixelShader = text.find("float4 main_frag(");
	REQUIRE(pixelShader != std::string::npos);
	CHECK(text.find("dd", text.find("if (", pixelShader)) > text.rfind("ddy("));
}
