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
 * TerrainSurfaceTests.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/xplane/xp_dsf.h>
#include <SceneryEditorX/xplane/xp_terrain_mesh.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <numbers>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// -------------------------------------------------------

using namespace SceneryEditorX::XPlane;
using Catch::Matchers::WithinAbs;
namespace fs = std::filesystem;

namespace
{
	/**
	 * @brief Whether a * b + c may be rounded once instead of twice. The compiler then picks where, so a sum written the same
	 * way here and in the module can differ in its last bits, and a ray through an edge can be decided either way.
	 */
#if defined(__FMA__) || defined(__ARM_FEATURE_FMA) || defined(__aarch64__) || defined(_M_ARM64)
	constexpr bool FUSED = true;
#else
	constexpr bool FUSED = false;
#endif

	constexpr double PI = 3.14159265358979323846;

	/** @brief Random numbers that are the same with every standard library (its distributions aren't). */
	class Dice
	{
	public:
		explicit Dice(const uint32_t seed) : m_Engine(seed) {}

		double Between(const double low, const double high) { return low + (high - low) * (m_Engine() / 4294967296.0); }
		int Below(const int count) { return static_cast<int>(m_Engine() % static_cast<uint32_t>(count)); }

	private:
		std::mt19937 m_Engine;
	};

	TerrainVertex Corner(const double x, const double y, const double z)
	{
		TerrainVertex vertex;
		vertex.x = static_cast<float>(x);
		vertex.y = static_cast<float>(y);
		vertex.z = static_cast<float>(z);
		return vertex;
	}

	// -------------------------------------------------------
	// Rays

	struct Ray
	{
		double origin[3] = { 0.0, 0.0, 0.0 };
		double direction[3] = { 0.0, -1.0, 0.0 };
		double maxDistance = 1e9;
	};

	Ray RayTo(const std::array<double, 3> &from, const std::array<double, 3> &to, const double maxDistance)
	{
		return Ray{ { from[0], from[1], from[2] }, { to[0] - from[0], to[1] - from[1], to[2] - from[2] }, maxDistance };
	}

	/** @brief What TerrainSurface::Raycast() has to answer: every triangle tested, one after the other. */
	struct RayLoop
	{
		struct Answer
		{
			bool hit = false;
			double distance = 0.0;
			uint32_t triangle = UINT32_MAX;
		};

		std::vector<float> positions;
		std::vector<uint32_t> triangles;
		std::vector<uint32_t> parts;	// By triangle

		explicit RayLoop(const std::vector<TerrainMeshPart> &meshes)
		{
			for (size_t m = 0; m < meshes.size(); ++m)
			{
				if (meshes[m].overlay)
					continue;
				const uint32_t base = static_cast<uint32_t>(positions.size() / 3);
				for (const TerrainVertex &vertex : meshes[m].vertices)
					positions.insert(positions.end(), { vertex.x, vertex.y, vertex.z });
				for (const uint32_t index : meshes[m].indices)
					triangles.push_back(base + index);
				parts.resize(triangles.size() / 3, static_cast<uint32_t>(m));
			}
		}

		/**
		 * @param edge How far past a triangle's edges a hit still counts, in barycentrics.
		 * @param onlyOver Leave out hits whose place isn't over the triangle: rounding, for a ray in the triangle's plane.
		 */
		[[nodiscard]] Answer Cast(const Ray &ray, const double edge = 0.0, const bool onlyOver = false) const
		{
			const double *origin = ray.origin, *direction = ray.direction;
			Answer answer;
			answer.distance = ray.maxDistance;
			for (uint32_t t = 0; t < parts.size(); ++t)
			{
				const float *a = &positions[triangles[t * 3] * 3];
				const float *b = &positions[triangles[t * 3 + 1] * 3];
				const float *c = &positions[triangles[t * 3 + 2] * 3];
				const double e1[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
				const double e2[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
				const double p[3] = { direction[1] * e2[2] - direction[2] * e2[1], direction[2] * e2[0] - direction[0] * e2[2], direction[0] * e2[1] - direction[1] * e2[0] };
				const double det = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
				if (std::abs(det) < 1e-12)
					continue;
				const double inverse = 1.0 / det;
				const double s[3] = { origin[0] - a[0], origin[1] - a[1], origin[2] - a[2] };
				const double u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) * inverse;
				if (u < -edge || u > 1.0 + edge)
					continue;
				const double q[3] = { s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0] };
				const double v = (direction[0] * q[0] + direction[1] * q[1] + direction[2] * q[2]) * inverse;
				if (v < -edge || u + v > 1.0 + edge)
					continue;
				const double along = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) * inverse;
				if (along < 0.0 || along >= answer.distance)
					continue;
				if (onlyOver && !IsOver(t, origin[0] + direction[0] * along, origin[2] + direction[2] * along))
					continue;
				answer = { true, along, t };
			}
			return answer;
		}

		/** @brief Whether a point of the ground plane is over a triangle's box, to 0.4 in (1 cm). */
		[[nodiscard]] bool IsOver(const uint32_t t, const double x, const double z) const
		{
			double low[2] = { 1e30, 1e30 }, high[2] = { -1e30, -1e30 };
			for (int k = 0; k < 3; ++k)
			{
				for (int axis = 0; axis < 2; ++axis)
				{
					const double value = positions[triangles[t * 3 + k] * 3 + axis * 2];
					low[axis] = std::min(low[axis], value);
					high[axis] = std::max(high[axis], value);
				}
			}
			return x >= low[0] - 0.01 && x <= high[0] + 0.01 && z >= low[1] - 0.01 && z <= high[1] + 0.01;
		}

		/** @brief The unit normal of a triangle, pointing up. */
		[[nodiscard]] std::array<double, 3> GetNormal(const uint32_t t) const
		{
			const float *a = &positions[triangles[t * 3] * 3], *b = &positions[triangles[t * 3 + 1] * 3], *c = &positions[triangles[t * 3 + 2] * 3];
			const double e[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, f[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
			std::array<double, 3> n = { e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0] };
			const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) * (n[1] < 0.0 ? -1.0 : 1.0);
			for (double &value : n)
				value /= length;
			return n;
		}
	};

	/** @brief Counts of what a run of rays met, so that a case can't pass on rays that all miss. */
	struct Tally
	{
		int rays = 0;
		int hits = 0;
	};

	/** @brief Raycast() and Pick() against the loop: the same hit, the same distance, the same triangle. */
	void CheckRay(const TerrainSurface &surface, const RayLoop &loop, const Ray &ray, Tally &tally, const bool onlyOver = false)
	{
		double distance = -1.0;
		TerrainHit place;
		const bool hit = surface.Raycast(ray.origin, ray.direction, ray.maxDistance, distance);
		const bool picked = surface.Pick(ray.origin, ray.direction, ray.maxDistance, place);
		const RayLoop::Answer expected = loop.Cast(ray, 0.0, onlyOver);
		++tally.rays;
		tally.hits += hit ? 1 : 0;

		bool right = picked == hit && (!hit || place.distance == distance);
		const double length = std::sqrt(ray.direction[0] * ray.direction[0] + ray.direction[1] * ray.direction[1] + ray.direction[2] * ray.direction[2]);
		if constexpr (FUSED)
		{
			// Between what counts a hair past the edges and what only counts a hair inside them
			const RayLoop::Answer most = loop.Cast(ray, 1e-9, onlyOver), least = loop.Cast(ray, -1e-9, onlyOver);
			const double tolerance = 1e-5 / length;
			right = right && (!least.hit || (hit && distance <= least.distance + tolerance)) && (!hit || (most.hit && distance >= most.distance - tolerance));
		}
		else
		{
			right = right && hit == expected.hit && distance == expected.distance;
			if (right && hit)
			{
				const std::array<double, 3> normal = loop.GetNormal(expected.triangle);
				const auto first = std::ranges::lower_bound(loop.parts, place.part) - loop.parts.begin();	// The part's first triangle
				right = place.part == loop.parts[expected.triangle] && first + static_cast<std::ptrdiff_t>(place.triangle) == static_cast<std::ptrdiff_t>(expected.triangle);
				for (int axis = 0; axis < 3; ++axis)
					right = right && std::abs(place.facetNormal[axis] - normal[axis]) < 1e-4;
			}
		}
		if (right && hit)
		{
			const double at[3] = { place.x, place.y, place.z };
			for (int axis = 0; axis < 3; ++axis)
				right = right && std::abs(at[axis] - (ray.origin[axis] + ray.direction[axis] * distance)) < 1e-6;
		}
		if (right)
			return;
		INFO("from " << ray.origin[0] << ", " << ray.origin[1] << ", " << ray.origin[2] << " along " << ray.direction[0] << ", " << ray.direction[1] << ", " << ray.direction[2]
					 << " up to " << ray.maxDistance);
		INFO("surface: " << (hit ? "hit" : "miss") << " at " << distance << ", part " << place.part << "; loop: " << (expected.hit ? "hit" : "miss") << " at " << expected.distance
						 << ", triangle " << expected.triangle);
		CHECK(right);
	}

	// -------------------------------------------------------
	// Terrains

	/**
	 * @brief Hills as a tile has them: irregular triangles over [0, count * spacing] in x and z, corners shifted off the
	 * regular grid (by shift of its spacing at most) but not on the outline, diagonals either way. Parts: 0 the western half,
	 * 1 a border overlay, 2 a part without triangles, 3 the eastern half, 4 (with a lake) two triangles of water many cells
	 * wide in the middle.
	 */
	std::vector<TerrainMeshPart> Hills(const uint32_t seed, const int count, const double spacing, const bool lake, const double shift = 0.35)
	{
		Dice dice(seed);
		std::vector<TerrainMeshPart> parts(lake ? 5 : 4);
		const double lakeLevel = 3.0;
		const int low = lake ? count / 3 : count, high = lake ? count - count / 3 : count;
		std::vector<TerrainVertex> corners;
		for (int i = 0; i <= count; ++i)
		{
			for (int j = 0; j <= count; ++j)
			{
				const bool shore = (i == low || i == high) && j >= low && j <= high, bank = (j == low || j == high) && i >= low && i <= high;
				const bool fixedX = i == 0 || i == count || shore || bank, fixedZ = j == 0 || j == count || shore || bank;
				const double x = (i + (fixedX ? 0.0 : dice.Between(-shift, shift))) * spacing;
				const double z = (j + (fixedZ ? 0.0 : dice.Between(-shift, shift))) * spacing;
				const double y = shore || bank ? lakeLevel : 40.0 * std::sin(x / 310.0) * std::cos(z / 270.0) + 6.0 * std::sin(x / 41.0 + z / 53.0) + dice.Between(-1.0, 1.0);
				TerrainVertex vertex = Corner(x, y, z);
				vertex.nx = static_cast<float>(dice.Between(-0.3, 0.3));
				vertex.nz = static_cast<float>(dice.Between(-0.3, 0.3));
				vertex.ny = std::sqrt(1.0f - vertex.nx * vertex.nx - vertex.nz * vertex.nz);
				corners.push_back(vertex);
			}
		}
		for (TerrainMeshPart &part : parts)
			part.definition = "test.ter";
		parts[0].vertices = corners;
		parts[3].vertices = corners;
		parts[1].overlay = true;
		parts[1].vertices = { Corner(0, 500, 0), Corner(spacing, 500, 0), Corner(0, 500, spacing) };
		parts[1].indices = { 0, 2, 1 };
		parts[2].vertices = { Corner(1, 1, 1) };
		for (int i = 0; i < count; ++i)
		{
			for (int j = 0; j < count; ++j)
			{
				if (i >= low && i < high && j >= low && j < high)
					continue;
				const uint32_t a = static_cast<uint32_t>(i * (count + 1) + j), b = a + static_cast<uint32_t>(count) + 1, c = b + 1, d = a + 1;
				std::vector<uint32_t> &indices = parts[i < count / 2 ? 0 : 3].indices;
				if (dice.Below(2) == 0)
					indices.insert(indices.end(), { a, c, b, a, d, c });
				else
					indices.insert(indices.end(), { a, d, b, b, d, c });
			}
		}
		if (lake)
		{
			const double l = low * spacing, h = high * spacing;
			parts[4].definition = "terrain_Water";
			parts[4].water = true;
			parts[4].vertices = { Corner(l, lakeLevel, l), Corner(h, lakeLevel, l), Corner(h, lakeLevel, h), Corner(l, lakeLevel, h) };
			parts[4].indices = { 0, 2, 1, 0, 3, 2 };
		}
		return parts;
	}

	/** @brief Triangles anywhere, from a yard to a mile, over and across each other, some upright and some without an area. */
	std::vector<TerrainMeshPart> Tangle(const uint32_t seed, const int triangles)
	{
		Dice dice(seed);
		std::vector<TerrainMeshPart> parts(3);
		for (int t = 0; t < triangles; ++t)
		{
			TerrainMeshPart &part = parts[static_cast<size_t>(dice.Below(3))];
			const double size = std::pow(10.0, dice.Between(0.0, 3.2)), x = dice.Between(-1000.0, 1000.0), y = dice.Between(-100.0, 100.0), z = dice.Between(-1000.0, 1000.0);
			const uint32_t base = static_cast<uint32_t>(part.vertices.size());
			const int kind = dice.Below(20);
			for (int k = 0; k < 3; ++k)
				part.vertices.push_back(Corner(x + dice.Between(-size, size), y + 0.3 * dice.Between(-size, size), z + dice.Between(-size, size)));
			if (kind == 0)			// Seen from above it is a line
				part.vertices[base + 2].x = part.vertices[base + 1].x = part.vertices[base].x;
			else if (kind == 1)		// No area at all
				part.vertices[base + 2] = part.vertices[base + 1];
			part.indices.insert(part.indices.end(), { base, base + 1, base + 2 });
		}
		return parts;
	}

	/** @brief All kinds of rays over a terrain that covers [low, high] in x and z. */
	std::vector<std::pair<std::string, std::vector<Ray>>> MakeRays(const uint32_t seed, const RayLoop &loop, const double low, const double high, const double spacing)
	{
		constexpr int EACH = 400;
		Dice dice(seed);
		const double size = high - low;
		const auto inside = [&] { return dice.Between(low, high); };
		const auto around = [&] { return dice.Between(low - 0.5 * size, high + 0.5 * size); };
		const auto border = [&] { return low + spacing * dice.Below(static_cast<int>(size / spacing) + 1); };
		const auto sign = [&] { return dice.Below(2) == 0 ? -1.0 : 1.0; };
		const auto corner = [&]
		{
			const float *position = &loop.positions[loop.triangles[static_cast<size_t>(dice.Below(static_cast<int>(loop.triangles.size())))] * 3];
			return std::array<double, 3>{ position[0], position[1], position[2] };
		};

		std::vector<std::pair<std::string, std::vector<Ray>>> kinds;
		const auto add = [&](const std::string &name, const auto &make)
		{
			std::vector<Ray> rays;
			for (int i = 0; i < EACH; ++i)
				rays.push_back(make(i));
			kinds.emplace_back(name, std::move(rays));
		};
		add("any direction", [&](int)
		{
			// Of any length too: distances are in the direction's units
			const double scale = std::pow(10.0, dice.Between(-2.0, 2.0));
			Ray ray = RayTo({ around(), dice.Between(-100.0, 400.0), around() }, { around(), dice.Between(-300.0, 300.0), around() }, 0.0);
			for (double &value : ray.direction)
				value *= scale;
			ray.maxDistance = dice.Below(3) == 0 ? std::numeric_limits<double>::infinity() : dice.Between(0.0, 3.0) / scale;
			return ray;
		});
		add("a camera's", [&](int)
		{
			return RayTo({ around(), dice.Between(20.0, 800.0), around() }, { inside(), dice.Between(-20.0, 20.0), inside() }, 5.0);
		});
		add("grazing", [&](int)
		{
			const double heading = dice.Between(0.0, 2.0 * PI);
			return Ray{ { inside(), dice.Between(-10.0, 60.0), inside() }, { std::cos(heading), dice.Between(-0.02, 0.02), std::sin(heading) }, 3.0 * size };
		});
		add("along cell borders", [&](const int i)
		{
			// Exactly on the border, and a hair on either side of it
			const double across = border() + (i % 3 - 1) * 1e-10, along = around(), dive = dice.Between(-0.3, 0.05);
			const bool x = dice.Below(2) == 0;
			return Ray{ { x ? along : across, dice.Between(0.0, 120.0), x ? across : along }, { x ? sign() : 0.0, dive, x ? 0.0 : sign() }, 3.0 * size };
		});
		add("through cell corners", [&](int)
		{
			return Ray{ { border(), dice.Between(0.0, 150.0), border() }, { sign(), dice.Between(-0.4, 0.05), sign() }, 3.0 * size };
		});
		add("through corners", [&](const int i)
		{
			// The corner itself is at distance 1, where a hit doesn't count any more with a maximum of 1
			const double furthest[3] = { 1.0, 1.0 + 1e-9, 50.0 };
			return RayTo({ around(), dice.Between(-60.0, 300.0), around() }, corner(), furthest[i % 3]);
		});
		add("straight up and down", [&](const int i)
		{
			const std::array<double, 3> place = i % 3 == 0 ? corner() : i % 3 == 1 ? std::array<double, 3>{ border(), 0.0, border() } : std::array<double, 3>{ inside(), 0.0, inside() };
			return Ray{ { place[0], dice.Between(-200.0, 200.0), place[2] }, { 0.0, sign() * dice.Between(0.1, 3.0), 0.0 }, 1e6 };
		});
		add("all but vertical", [&](int)
		{
			const double lean = std::pow(10.0, dice.Between(-310.0, -2.0));
			return Ray{ { inside(), dice.Between(50.0, 400.0), inside() }, { sign() * lean, -1.0, sign() * lean * dice.Between(0.0, 1.0) }, 1e4 };
		});
		return kinds;
	}

	// -------------------------------------------------------

	/** @brief A place's fields, bit for bit. */
	bool SameHit(const TerrainHit &a, const TerrainHit &b)
	{
		return a.x == b.x && a.y == b.y && a.z == b.z && a.distance == b.distance && a.part == b.part && a.triangle == b.triangle && std::ranges::equal(a.normal, b.normal) &&
			   std::ranges::equal(a.facetNormal, b.facetNormal);
	}

	bool SameVertices(const std::vector<OverlayVertex> &a, const std::vector<OverlayVertex> &b)
	{
		return std::ranges::equal(a, b, [](const OverlayVertex &p, const OverlayVertex &q)
		{
			return p.x == q.x && p.y == q.y && p.z == q.z && p.u == q.u && p.v == q.v && p.nx == q.nx && p.ny == q.ny && p.nz == q.nz;
		});
	}

	/** @brief How many of a run of queries of every kind two surfaces over [0, size] answer differently. */
	int CountDifferences(const TerrainSurface &a, const TerrainSurface &b, const double size)
	{
		Dice dice(97);
		int different = a.GetTriangleCount() != b.GetTriangleCount() ? 1 : 0;
		for (int i = 0; i < 400; ++i)
		{
			const double x = dice.Between(-0.1 * size, 1.1 * size), z = dice.Between(-0.1 * size, 1.1 * size);
			float yA = -1.0f, yB = -1.0f, normalA[3] = {}, normalB[3] = {};
			const bool onA = a.HeightAt(x, z, yA, normalA), onB = b.HeightAt(x, z, yB, normalB);
			different += onA != onB || yA != yB || !std::ranges::equal(normalA, normalB) ? 1 : 0;

			TerrainHit hitA, hitB;
			different += a.Probe(x, z, hitA) != b.Probe(x, z, hitB) || !SameHit(hitA, hitB) ? 1 : 0;

			const Ray ray{ { x, dice.Between(-50.0, 300.0), z }, { dice.Between(-1.0, 1.0), dice.Between(-0.6, 0.2), dice.Between(-1.0, 1.0) }, 1e5 };
			double distanceA = 0.0, distanceB = 0.0;
			different += a.Raycast(ray.origin, ray.direction, ray.maxDistance, distanceA) != b.Raycast(ray.origin, ray.direction, ray.maxDistance, distanceB) || distanceA != distanceB ? 1 : 0;
			different += a.Pick(ray.origin, ray.direction, ray.maxDistance, hitA) != b.Pick(ray.origin, ray.direction, ray.maxDistance, hitB) || !SameHit(hitA, hitB) ? 1 : 0;

			// A flat quad over several triangles
			std::vector<OverlayVertex> quad(4);
			for (int k = 0; k < 4; ++k)
			{
				quad[k].x = static_cast<float>(x + (k == 1 || k == 2 ? 0.07 * size : 0.0));
				quad[k].z = static_cast<float>(z + (k >= 2 ? 0.05 * size : 0.0));
				quad[k].y = 0.05f;
			}
			std::vector<OverlayVertex> drapedA = quad, drapedB = quad, liftedA = quad, liftedB = quad, placedA = quad, placedB = quad;
			std::vector<uint32_t> indicesA = { 0, 2, 1, 0, 3, 2 }, indicesB = indicesA, piecesA = indicesA, piecesB = indicesA;
			a.Drape(drapedA, indicesA);
			b.Drape(drapedB, indicesB);
			a.Lift(liftedA);
			b.Lift(liftedB);
			const double axes[3][3] = { { 0.8, 0.0, 0.6 }, { 0.0, 1.0, 0.0 }, { -0.6, 0.0, 0.8 } }, origin[3] = { 0.1 * size, 4.0, 0.2 * size };
			const bool overA = a.DrapePlaced(placedA, piecesA, axes, origin), overB = b.DrapePlaced(placedB, piecesB, axes, origin);
			different += !SameVertices(drapedA, drapedB) || indicesA != indicesB || !SameVertices(liftedA, liftedB) || overA != overB || !SameVertices(placedA, placedB) || piecesA != piecesB ? 1 : 0;
		}
		return different;
	}

	// -------------------------------------------------------
	// Areas

	/** @brief How far a triangle is from a filled ring, 0 when they meet. */
	double DistanceToRing(const std::array<Point2, 3> &triangle, const std::vector<Point2> &ring)
	{
		const auto cross = [](const Point2 &o, const Point2 &p, const Point2 &q) { return (p.x - o.x) * (q.z - o.z) - (p.z - o.z) * (q.x - o.x); };
		const auto inRing = [&](const Point2 &p)
		{
			bool in = false;
			for (size_t i = 0; i < ring.size(); ++i)
			{
				const Point2 &a = ring[i], &b = ring[(i + 1) % ring.size()];
				if ((a.z > p.z) != (b.z > p.z) && p.x < a.x + (p.z - a.z) / (b.z - a.z) * (b.x - a.x))
					in = !in;
			}
			return in;
		};
		const auto toSegment = [](const Point2 &p, const Point2 &a, const Point2 &b)
		{
			const double dx = b.x - a.x, dz = b.z - a.z, length2 = dx * dx + dz * dz;
			const double t = length2 > 0.0 ? std::clamp(((p.x - a.x) * dx + (p.z - a.z) * dz) / length2, 0.0, 1.0) : 0.0;
			return std::hypot(p.x - a.x - t * dx, p.z - a.z - t * dz);
		};
		const double turn = cross(triangle[0], triangle[1], triangle[2]) < 0.0 ? -1.0 : 1.0;
		if (turn * cross(triangle[0], triangle[1], ring[0]) >= 0.0 && turn * cross(triangle[1], triangle[2], ring[0]) >= 0.0 && turn * cross(triangle[2], triangle[0], ring[0]) >= 0.0)
			return 0.0;
		double distance = std::numeric_limits<double>::infinity();
		for (int k = 0; k < 3; ++k)
		{
			const Point2 &p = triangle[k], &q = triangle[(k + 1) % 3];
			if (inRing(p))
				return 0.0;
			for (size_t i = 0; i < ring.size(); ++i)
			{
				const Point2 &a = ring[i], &b = ring[(i + 1) % ring.size()];
				if (cross(a, b, p) * cross(a, b, q) < 0.0 && cross(p, q, a) * cross(p, q, b) < 0.0)
					return 0.0;
				distance = std::min({ distance, toSegment(p, a, b), toSegment(a, p, q), toSegment(b, p, q) });
			}
		}
		return distance;
	}

	/** @brief A star of points around a place, as uneven as a hand-drawn outline. */
	std::vector<Point2> Star(Dice &dice, const Point2 &center, const double radius, const int points)
	{
		std::vector<Point2> ring;
		for (int i = 0; i < points; ++i)
		{
			const double angle = 2.0 * PI * i / points, r = radius * dice.Between(0.3, 1.0);
			ring.push_back({ center.x + r * std::cos(angle), center.z + r * std::sin(angle) });
		}
		return ring;
	}

	/** @brief A ring from latitude / longitude pairs. */
	std::vector<Point2> GeoRing(const GeoProjection &projection, const std::vector<std::pair<double, double>> &places)
	{
		std::vector<Point2> ring;
		for (const auto &[latitude, longitude] : places)
			ring.push_back(projection.ToLocal(latitude, longitude));
		return ring;
	}

	std::vector<Point2> GeoBox(const GeoProjection &projection, const double west, const double south, const double east, const double north)
	{
		return GeoRing(projection, { { south, west }, { south, east }, { north, east }, { north, west } });
	}

	void CheckBox(const TerrainTileBox &tile, const int latitude, const int longitude, const double west, const double south, const double east, const double north)
	{
		CHECK(tile.latitude == latitude);
		CHECK(tile.longitude == longitude);
		CHECK_THAT(tile.west, WithinAbs(west, 1e-9));
		CHECK_THAT(tile.south, WithinAbs(south, 1e-9));
		CHECK_THAT(tile.east, WithinAbs(east, 1e-9));
		CHECK_THAT(tile.north, WithinAbs(north, 1e-9));
	}
}

// -------------------------------------------------------

TEST_CASE("Rays through the terrain's grid meet what testing every triangle meets", "[terrain][surface]")
{
	struct Case
	{
		std::string name;
		std::vector<TerrainMeshPart> parts;
		double low = 0.0, high = 0.0;
		double spacing = 0.0;
	};
	// TerrainSurface puts about two triangles in a cell, so the first terrain's cells are the 164 ft (50 m) squares it is made of
	const std::vector<Case> cases = { { "hills", Hills(1, 32, 50.0, false), 0.0, 1600.0, 50.0 },
									  { "hills around a lake", Hills(2, 36, 40.0, true), 0.0, 1440.0, 40.0 },
									  { "hills with every corner on a cell's", Hills(7, 30, 50.0, false, 0.0), 0.0, 1500.0, 50.0 },
									  { "a tangle", Tangle(3, 1500), -1500.0, 1500.0, 75.0 },
									  { "a few large triangles", Tangle(4, 12), -1500.0, 1500.0, 300.0 },
									  { "a strip narrower than a cell", { [] { TerrainMeshPart part; part.vertices = { Corner(0, 0, 0), Corner(900, 5, 0), Corner(900, 0, 2), Corner(0, 3, 2) }; part.indices = { 0, 2, 1, 0, 3, 2 }; return part; }() }, 0.0, 900.0, 100.0 } };
	uint32_t seed = 100;
	for (const Case &terrain : cases)
	{
		TerrainSurface surface;
		surface.Build(terrain.parts);
		const RayLoop loop(terrain.parts);
		REQUIRE(surface.GetTriangleCount() == loop.parts.size());
		Tally all;
		for (const auto &[kind, rays] : MakeRays(++seed, loop, terrain.low, terrain.high, terrain.spacing))
		{
			INFO(terrain.name << ", rays " << kind);
			Tally tally;
			for (const Ray &ray : rays)
				CheckRay(surface, loop, ray, tally);
			all.rays += tally.rays;
			all.hits += tally.hits;
			// Some of every kind hit, and all but the vertical ones, which are over the terrain, miss sometimes
			if (terrain.name.starts_with("hills"))
			{
				CHECK(tally.hits > 40);
				CHECK((tally.hits < tally.rays || kind == "all but vertical"));
			}
		}
		INFO(terrain.name);
		CHECK(all.hits > 100);
	}
}

TEST_CASE("A ray's nearest hit may be listed in a later cell than a farther one", "[terrain][surface]")
{
	// A slope over the whole terrain, which the ray reaches at x = 900, and a roof in the way at x = 500: the slope is in the
	// very first cell the ray crosses, the roof in the middle
	TerrainMeshPart slope, roof, corners;
	slope.vertices = { Corner(0, 0, -500), Corner(1000, 0, -500), Corner(1000, 0, 500), Corner(0, 0, 500) };
	slope.indices = { 0, 2, 1, 0, 3, 2 };
	roof.vertices = { Corner(490, 40, -10), Corner(510, 40, -10), Corner(510, 40, 10), Corner(490, 40, 10) };
	roof.indices = { 0, 2, 1, 0, 3, 2 };
	// Small triangles far from the ray, so that the cells are small
	for (int i = 0; i < 400; ++i)
	{
		const uint32_t base = static_cast<uint32_t>(corners.vertices.size());
		corners.vertices.insert(corners.vertices.end(), { Corner(2 * i, -5, 480), Corner(2 * i + 1, -5, 480), Corner(2 * i, -5, 481) });
		corners.indices.insert(corners.indices.end(), { base, base + 2, base + 1 });
	}
	const double origin[3] = { 0.0, 90.0, 0.5 }, direction[3] = { 1.0, -0.1, 0.0 }, back[3] = { 1000.0, 0.0, 0.5 }, up[3] = { -1.0, 0.08, 0.0 };
	double distance = 0.0;

	TerrainSurface surface;
	for (const std::vector<TerrainMeshPart> &parts : { std::vector<TerrainMeshPart>{ slope, roof, corners }, std::vector<TerrainMeshPart>{ corners, roof, slope } })
	{
		surface.Build(parts);
		TerrainHit hit;
		REQUIRE(surface.Pick(origin, direction, 1e6, hit));
		CHECK_THAT(hit.distance, WithinAbs(500.0, 1e-9));
		CHECK(hit.part == 1);
		REQUIRE(surface.Raycast(origin, direction, 1e6, distance));
		CHECK_THAT(distance, WithinAbs(500.0, 1e-9));
		// The other way, from below: the slope's far edge first, then the roof
		REQUIRE(surface.Pick(back, up, 1e6, hit));
		CHECK_THAT(hit.distance, WithinAbs(0.0, 1e-9));
		// Beyond the roof the slope is next
		const double past[3] = { 520.0, 38.0, 0.5 };
		REQUIRE(surface.Raycast(past, direction, 1e6, distance));
		CHECK_THAT(distance, WithinAbs(380.0, 1e-9));
	}

	// Without the roof the slope is hit in the last cell but few
	surface.Build({ slope, corners });
	REQUIRE(surface.Raycast(origin, direction, 1e6, distance));
	CHECK_THAT(distance, WithinAbs(900.0, 1e-9));
}

TEST_CASE("What a ray's length, start and end mean", "[terrain][surface]")
{
	const std::vector<TerrainMeshPart> parts = Hills(5, 10, 50.0, false);
	TerrainSurface surface;
	surface.Build(parts);
	float ground = 0.0f;
	REQUIRE(surface.HeightAt(120.0, 230.0, ground));
	const double origin[3] = { 120.0, 100.0, 230.0 }, down[3] = { 0.0, -4.0, 0.0 };
	const double expected = (100.0 - ground) / 4.0;		// In lengths of the direction, 13 ft (4 m)
	double distance = 0.0;
	REQUIRE(surface.Raycast(origin, down, 1000.0, distance));
	CHECK_THAT(distance, WithinAbs(expected, 1e-4));

	// Up to the maximum, without it
	const double hit = distance;
	CHECK_FALSE(surface.Raycast(origin, down, hit * 0.999, distance));
	CHECK(distance == hit * 0.999);
	CHECK(surface.Raycast(origin, down, hit * 1.001, distance));
	CHECK(surface.Raycast(origin, down, std::numeric_limits<double>::infinity(), distance));
	CHECK(distance == hit);
	CHECK_FALSE(surface.Raycast(origin, down, 0.0, distance));
	CHECK_FALSE(surface.Raycast(origin, down, -10.0, distance));

	// Never behind the start, and from below too
	const double up[3] = { 0.0, 1.0, 0.0 }, below[3] = { 120.0, -300.0, 230.0 };
	CHECK_FALSE(surface.Raycast(origin, up, 1000.0, distance));
	REQUIRE(surface.Raycast(below, up, 1000.0, distance));
	CHECK_THAT(distance, WithinAbs(300.0 + ground, 1e-3));

	// Beside the terrain, away from it, and numbers that aren't any
	const double beside[3] = { 700.0, 50.0, 230.0 }, away[3] = { 1.0, -0.1, 0.0 }, toward[3] = { -1.0, -0.1, 0.0 }, still[3] = { 0.0, 0.0, 0.0 };
	const double nowhere[3] = { std::nan(""), 0.0, 0.0 }, endless[3] = { 0.0, -std::numeric_limits<double>::infinity(), 0.0 };
	TerrainHit untouched;
	untouched.part = 77;
	CHECK_FALSE(surface.Pick(beside, down, 1e6, untouched));
	CHECK_FALSE(surface.Pick(beside, away, 1e6, untouched));
	CHECK_FALSE(surface.Pick(origin, still, 1e6, untouched));
	CHECK_FALSE(surface.Pick(nowhere, down, 1e6, untouched));
	CHECK_FALSE(surface.Pick(origin, endless, 1e6, untouched));
	CHECK_FALSE(surface.Pick(origin, down, std::nan(""), untouched));
	CHECK(untouched.part == 77);
	CHECK(untouched.distance == 0.0);
	CHECK(surface.Raycast(beside, toward, 1e6, distance));

	const TerrainSurface empty;
	CHECK_FALSE(empty.Raycast(origin, down, 1000.0, distance));
	CHECK(distance == 1000.0);
	CHECK_FALSE(empty.Pick(origin, down, 1000.0, untouched));
	CHECK_FALSE(empty.Probe(120.0, 230.0, untouched));
}

TEST_CASE("Rays in the plane of a slope only hit it where they are over it", "[terrain][surface]")
{
	// An even slope with numbers that floats hold exactly: whether a ray in its plane meets a triangle is down to the rounding
	// of the ray, and so is where. The loop then names triangles the ray is nowhere near; the surface leaves those out.
	std::vector<TerrainMeshPart> parts = Hills(6, 12, 640.0, false);
	const auto plane = [](const double x, const double z) { return 0.125 * x + 0.0625 * z; };
	for (TerrainMeshPart &part : parts)
	{
		for (TerrainVertex &vertex : part.vertices)
		{
			vertex.x = 16.0f * std::round(vertex.x / 16.0f);
			vertex.z = 16.0f * std::round(vertex.z / 16.0f);
			vertex.y = static_cast<float>(plane(vertex.x, vertex.z));
		}
	}
	TerrainSurface surface;
	surface.Build(parts);
	const RayLoop loop(parts);
	constexpr double SIZE = 12 * 640.0;
	Dice dice(61);
	Tally tally;
	int astray = 0, offGround = 0;
	for (int i = 0; i < 3000; ++i)
	{
		const double x = dice.Between(0.0, SIZE), z = dice.Between(0.0, SIZE), heading = dice.Between(0.0, 2.0 * PI);
		const Ray ray{ { x, plane(x, z), z }, { std::cos(heading), plane(std::cos(heading), std::sin(heading)), std::sin(heading) }, 1e5 };
		CheckRay(surface, loop, ray, tally, true);
		const RayLoop::Answer raw = loop.Cast(ray);
		astray += raw.hit && !loop.IsOver(raw.triangle, x + ray.direction[0] * raw.distance, z + ray.direction[2] * raw.distance) ? 1 : 0;
		TerrainHit hit;
		if (surface.Pick(ray.origin, ray.direction, ray.maxDistance, hit))
		{
			const float y = surface.HeightOr(std::clamp(hit.x, 0.0, SIZE), std::clamp(hit.z, 0.0, SIZE), -1e6f);
			offGround += std::abs(hit.y - y) > 0.01 ? 1 : 0;
		}
	}
	CHECK(astray > 100);	// Otherwise the slope isn't one this case is about
	CHECK(offGround == 0);
	CHECK(tally.hits > 100);
}

TEST_CASE("A place on the terrain: height, both normals and part", "[terrain][surface]")
{
	// Two faces along x = z, y = 0.1 z where x > z and y = 0.1 x where z > x, in a part each, with an overlay and an empty part around
	std::vector<TerrainMeshPart> parts(6);
	parts[0].overlay = true;
	parts[0].vertices = { Corner(0, 50, 0), Corner(100, 50, 0), Corner(0, 50, 100) };
	parts[0].indices = { 0, 2, 1 };
	parts[2].vertices = { Corner(0, 0, 0), Corner(100, 0, 0), Corner(100, 10, 100) };
	parts[2].indices = { 0, 2, 1 };
	parts[2].vertices[0].nx = 0.6f;
	parts[2].vertices[0].ny = 0.8f;
	parts[3].overlay = true;
	parts[4].vertices = { Corner(0, 0, 0), Corner(100, 10, 100), Corner(0, 0, 100) };
	parts[4].indices = { 0, 1, 2 };		// Wound the other way: the normal points up all the same
	TerrainSurface surface;
	surface.Build(parts);
	REQUIRE(surface.GetTriangleCount() == 2);

	const double slope = 1.0 / std::sqrt(1.01);
	const auto check = [&](const TerrainHit &hit, const uint32_t part, const double nx, const double nz)
	{
		CHECK(hit.part == part);
		CHECK(hit.triangle == 0);
		CHECK_THAT(hit.facetNormal[0], WithinAbs(nx, 1e-6));
		CHECK_THAT(hit.facetNormal[1], WithinAbs(slope, 1e-6));
		CHECK_THAT(hit.facetNormal[2], WithinAbs(nz, 1e-6));
	};
	TerrainHit hit;
	hit.distance = 5.0;
	REQUIRE(surface.Probe(75.0, 25.0, hit));
	CHECK(hit.x == 75.0);
	CHECK(hit.z == 25.0);
	CHECK_THAT(hit.y, WithinAbs(2.5, 1e-5));
	CHECK(hit.distance == 0.0);
	check(hit, 2, 0.0, -0.1 * slope);
	// A quarter of the way from the two corners with straight normals to the one that leans by 0.6
	const double length = std::hypot(0.25 * 0.6, 0.25 * 0.8 + 0.75);
	CHECK_THAT(hit.normal[0], WithinAbs(0.15 / length, 1e-6));
	CHECK_THAT(hit.normal[1], WithinAbs(0.95 / length, 1e-6));
	CHECK_THAT(hit.normal[2], WithinAbs(0.0, 1e-6));

	REQUIRE(surface.Probe(25.0, 75.0, hit));
	check(hit, 4, -0.1 * slope, 0.0);
	CHECK(hit.normal[1] == 1.0f);

	const double origin[3] = { 35.0, 104.0, 75.0 }, direction[3] = { -0.2, -2.0, 0.0 };
	REQUIRE(surface.Pick(origin, direction, 1000.0, hit));
	const double distance = (104.0 - 3.5) / (2.0 - 0.02);		// 104 - 2 t = 0.1 (35 - 0.2 t)
	CHECK_THAT(hit.distance, WithinAbs(distance, 1e-5));
	CHECK_THAT(hit.x, WithinAbs(35.0 - 0.2 * distance, 1e-5));
	CHECK_THAT(hit.y, WithinAbs(104.0 - 2.0 * distance, 1e-5));
	CHECK(hit.z == 75.0);
	check(hit, 4, -0.1 * slope, 0.0);

	SECTION("On an edge both faces meet, the first one built is picked")
	{
		const double above[3] = { 50.0, 105.0, 50.0 }, down[3] = { 0.0, -1.0, 0.0 };
		REQUIRE(surface.Pick(above, down, 1000.0, hit));
		CHECK_THAT(hit.distance, WithinAbs(100.0, 1e-9));
		if constexpr (!FUSED)
			CHECK(hit.part == 2);
	}

	SECTION("Picks and probes agree over hills, and with HeightAt()")
	{
		surface.Build(Hills(8, 20, 30.0, true));
		Dice dice(9);
		int apart = 0, found = 0;
		for (int i = 0; i < 2000; ++i)
		{
			const double x = dice.Between(-20.0, 620.0), z = dice.Between(-20.0, 620.0), from[3] = { x, 900.0, z }, straight[3] = { 0.0, -1.0, 0.0 };
			float y = 0.0f, normal[3] = {};
			TerrainHit probed, picked;
			const bool ground = surface.HeightAt(x, z, y, normal);
			apart += surface.Probe(x, z, probed) != ground ? 1 : 0;
			if (!ground)
				continue;
			++found;
			apart += probed.y != static_cast<double>(y) || !std::ranges::equal(probed.normal, normal) ? 1 : 0;
			if (!surface.Pick(from, straight, 1e4, picked) || std::abs(picked.y - probed.y) > 1e-3 || picked.part != probed.part)
				++apart;
			for (int axis = 0; axis < 3; ++axis)
				apart += std::abs(picked.normal[axis] - probed.normal[axis]) > 1e-3 || picked.facetNormal[axis] != probed.facetNormal[axis] ? 1 : 0;
		}
		CHECK(found > 1500);
		CHECK(apart == 0);
	}
}

TEST_CASE("Several threads may ask one surface at a time", "[terrain][surface]")
{
	TerrainSurface surface;
	surface.Build(Hills(11, 40, 25.0, true));
	const auto ask = [&surface](const uint32_t seed)
	{
		Dice dice(seed);
		std::vector<TerrainHit> hits(3000);
		for (size_t i = 0; i < hits.size(); i += 3)
		{
			const Ray ray{ { dice.Between(0.0, 1000.0), dice.Between(20.0, 200.0), dice.Between(0.0, 1000.0) }, { dice.Between(-1.0, 1.0), dice.Between(-0.5, 0.0), dice.Between(-1.0, 1.0) }, 1e4 };
			surface.Pick(ray.origin, ray.direction, ray.maxDistance, hits[i]);
			surface.Probe(ray.origin[0], ray.origin[2], hits[i + 1]);
			surface.Raycast(ray.origin, ray.direction, ray.maxDistance, hits[i + 2].distance);
		}
		return hits;
	};
	std::vector<std::vector<TerrainHit>> alone;
	for (uint32_t t = 0; t < 4; ++t)
		alone.push_back(ask(200 + t));

	std::atomic<int> different{ 0 };	// Worker threads count, the main one checks
	std::vector<std::thread> threads;
	for (uint32_t t = 0; t < 4; ++t)
	{
		threads.emplace_back([&, t]
		{
			for (int round = 0; round < 4; ++round)
			{
				if (!std::ranges::equal(ask(200 + t), alone[t], SameHit))
					++different;
			}
		});
	}
	for (std::thread &thread : threads)
		thread.join();
	CHECK(different == 0);
}

// -------------------------------------------------------

TEST_CASE("New heights on the same triangles give the surface building them gives", "[terrain][surface]")
{
	const std::vector<TerrainMeshPart> before = Hills(21, 24, 50.0, true);
	constexpr double SIZE = 1200.0;
	std::vector<TerrainMeshPart> after = before;
	for (TerrainMeshPart &part : after)
	{
		for (TerrainVertex &vertex : part.vertices)
		{
			vertex.y += 30.0f * std::exp(-0.00002f * ((vertex.x - 500.0f) * (vertex.x - 500.0f) + (vertex.z - 400.0f) * (vertex.z - 400.0f)));
			std::swap(vertex.nx, vertex.nz);
		}
	}

	TerrainSurface surface, fresh, old;
	surface.Build(before);
	old.Build(before);
	fresh.Build(after);
	REQUIRE(CountDifferences(surface, old, SIZE) == 0);
	REQUIRE(CountDifferences(surface, fresh, SIZE) > 200);

	SECTION("Taken over")
	{
		REQUIRE(surface.SetHeights(after));
		CHECK(CountDifferences(surface, fresh, SIZE) == 0);
		// And back, as often as an edit needs
		REQUIRE(surface.SetHeights(before));
		CHECK(CountDifferences(surface, old, SIZE) == 0);
		REQUIRE(surface.SetHeights(before));
		CHECK(CountDifferences(surface, old, SIZE) == 0);
	}

	SECTION("Overlays don't lie on the surface: theirs may be anything")
	{
		after[1].vertices.push_back(Corner(1, 2, 3));
		after[1].indices.clear();
		REQUIRE(surface.SetHeights(after));
		CHECK(CountDifferences(surface, fresh, SIZE) == 0);
	}

	SECTION("Refused, with nothing changed, when more than heights differ")
	{
		const auto refused = [&](const std::string &what, const auto &change)
		{
			std::vector<TerrainMeshPart> parts = after;
			change(parts);
			INFO(what);
			CHECK_FALSE(surface.SetHeights(parts));
			CHECK(CountDifferences(surface, old, SIZE) == 0);
		};
		refused("a corner moved east", [](auto &parts) { parts[3].vertices.back().x += 0.001f; });
		refused("a corner moved south", [](auto &parts) { parts[4].vertices.back().z += 0.001f; });
		refused("a corner more", [](auto &parts) { parts[3].vertices.push_back(parts[3].vertices.back()); });
		refused("a corner less", [](auto &parts) { parts[2].vertices.clear(); });
		refused("a triangle more", [](auto &parts) { parts[4].indices.insert(parts[4].indices.end(), { 0, 2, 1 }); });
		refused("a triangle less", [](auto &parts) { parts[4].indices.resize(3); });
		refused("a triangle with other corners", [](auto &parts) { std::swap(parts[4].indices[1], parts[4].indices[2]); });
		refused("a part more", [](auto &parts) { parts.emplace_back(); });
		refused("a part less", [](auto &parts) { parts.pop_back(); });
		refused("no parts", [](auto &parts) { parts.clear(); });
		refused("two parts in the other order", [](auto &parts) { std::swap(parts[0], parts[3]); });
		refused("an overlay that is one no longer", [](auto &parts) { parts[1].overlay = false; });
		refused("ground turned into an overlay", [](auto &parts) { parts[4].overlay = true; });
		REQUIRE(surface.SetHeights(after));
		CHECK(CountDifferences(surface, fresh, SIZE) == 0);
	}

	SECTION("An empty surface has nothing to give heights to")
	{
		TerrainSurface empty;
		CHECK_FALSE(empty.SetHeights(after));
		CHECK_FALSE(empty.SetHeights({}));
		CHECK(empty.IsEmpty());
		surface.Clear();
		CHECK_FALSE(surface.SetHeights(before));
		CHECK(surface.IsEmpty());
	}
}

// -------------------------------------------------------

TEST_CASE("Each ring of a terrain area has its own margin", "[terrain][area]")
{
	const auto square = [](const double x, const double z) { return std::vector<Point2>{ { x, z }, { x + 100.0, z }, { x + 100.0, z + 100.0 }, { x, z + 100.0 } }; };
	TerrainArea area;
	area.rings = { square(0, 0), square(10000, 0), square(20000, 0) };
	area.margin = 500.0;
	area.margins = { 50.0, 0.0 };
	CHECK(area.GetMargin(0) == 50.0);
	CHECK(area.GetMargin(1) == 0.0);
	CHECK(area.GetMargin(2) == 500.0);		// Past the end of margins: the area's own
	const auto reaches = [&area](const double x) { return area.Overlaps({ x, 40.0 }, { x + 1.0, 40.0 }, { x, 41.0 }); };
	CHECK(reaches(149.0));
	CHECK_FALSE(reaches(151.0));
	CHECK(reaches(10099.0));
	CHECK(reaches(10100.0));				// Touching counts
	CHECK_FALSE(reaches(10101.0));
	CHECK(reaches(20599.0));
	CHECK_FALSE(reaches(20601.0));

	const GeoProjection projection(44.47, -73.15);
	double west, south, east, north;
	area.GetGeoBox(projection, west, south, east, north);
	const auto longitude = [&](const double x) { return -73.15 + x / projection.GetMetersPerDegreeLongitude(); };
	const auto latitude = [&](const double z) { return 44.47 - z / projection.GetMetersPerDegreeLatitude(); };
	CHECK_THAT(west, WithinAbs(longitude(-50.0), 1e-12));
	CHECK_THAT(east, WithinAbs(longitude(20600.0), 1e-12));
	CHECK_THAT(south, WithinAbs(latitude(600.0), 1e-12));
	CHECK_THAT(north, WithinAbs(latitude(-500.0), 1e-12));

	// An outline still without points takes no part
	area.rings.insert(area.rings.begin(), std::vector<Point2>{});
	area.margins = { 9000.0, 50.0, 0.0 };
	double west2, south2, east2, north2;
	area.GetGeoBox(projection, west2, south2, east2, north2);
	CHECK(west2 == west);
	CHECK(south2 == south);
	CHECK(east2 == east);
	CHECK(north2 == north);
	CHECK_FALSE(reaches(5000.0));
}

TEST_CASE("Triangles near outlines of any shape are the ones within the margin", "[terrain][area]")
{
	Dice dice(31);
	int kept = 0, tested = 0, wrong = 0;
	for (int round = 0; round < 40; ++round)
	{
		TerrainArea area;
		area.margin = dice.Between(0.0, 120.0);
		for (int r = 0; r <= round % 4; ++r)
		{
			// Single points and lines are rings too
			const int points = r == 0 ? 3 + dice.Below(60) : 1 + dice.Below(12);
			area.rings.push_back(Star(dice, { dice.Between(-1000.0, 1000.0), dice.Between(-1000.0, 1000.0) }, dice.Between(20.0, 700.0), points));
			if (round % 3 != 0)
				area.margins.push_back(dice.Below(4) == 0 ? 0.0 : dice.Between(0.0, 300.0));
		}
		for (int t = 0; t < 400; ++t)
		{
			const double x = dice.Between(-1500.0, 1500.0), z = dice.Between(-1500.0, 1500.0), size = std::pow(10.0, dice.Between(0.5, 3.0));
			const std::array<Point2, 3> triangle = { Point2{ x, z }, Point2{ x + dice.Between(-size, size), z + dice.Between(-size, size) }, Point2{ x + dice.Between(-size, size), z + dice.Between(-size, size) } };
			bool expected = false;
			for (size_t r = 0; r < area.rings.size(); ++r)
				expected = expected || DistanceToRing(triangle, area.rings[r]) <= area.GetMargin(r);
			++tested;
			kept += expected ? 1 : 0;
			wrong += area.Overlaps(triangle[0], triangle[1], triangle[2]) != expected ? 1 : 0;
		}
	}
	CHECK(wrong == 0);
	CHECK(kept > tested / 10);
	CHECK(kept < tested * 9 / 10);
}

TEST_CASE("Terrain meshes keep the triangles each ring reaches", "[terrain][area]")
{
	// A tile's corner as a grid of 40 x 40 squares of 0.002 degree, about 730 x 520 ft (222 x 159 m)
	const GeoProjection projection(44.04, -72.96);
	DsfFile dsf;
	dsf.west = -73.0;
	dsf.south = 44.0;
	dsf.east = -72.0;
	dsf.north = 45.0;
	dsf.terrainDefinitions = { "test.ter" };
	DsfTerrainPatch patch;
	patch.planes = 5;
	constexpr int COUNT = 40;
	for (int i = 0; i <= COUNT; ++i)
	{
		for (int j = 0; j <= COUNT; ++j)
			patch.points.insert(patch.points.end(), { -73.0 + i * 0.002, 44.0 + j * 0.002, 100.0, 0.0, 0.0 });
	}
	for (int i = 0; i < COUNT; ++i)
	{
		for (int j = 0; j < COUNT; ++j)
		{
			const uint32_t a = static_cast<uint32_t>(i * (COUNT + 1) + j), b = a + COUNT + 1;
			patch.indices.insert(patch.indices.end(), { a, b, b + 1, a, b + 1, a + 1 });
		}
	}
	dsf.terrainPatches = { patch };

	TerrainBuildOptions options;
	options.datumElevation = 100.0;
	// The second outline has no margin, so it runs between the grid's lines: on one, rounding would say what it touches
	options.area.rings = { GeoBox(projection, -72.99, 44.01, -72.985, 44.015), GeoBox(projection, -72.9405, 44.0595, -72.9345, 44.0655) };
	options.area.margin = 5000.0;
	options.area.margins = { 1000.0, 0.0 };
	uint32_t expected = 0;
	for (size_t t = 0; t < patch.indices.size(); t += 3)
	{
		std::array<Point2, 3> triangle;
		for (int k = 0; k < 3; ++k)
			triangle[k] = projection.ToLocal(patch.GetPoint(patch.indices[t + k])[1], patch.GetPoint(patch.indices[t + k])[0]);
		expected += DistanceToRing(triangle, options.area.rings[0]) <= 1000.0 || DistanceToRing(triangle, options.area.rings[1]) <= 0.0 ? 1 : 0;
	}
	std::vector<TerrainMeshPart> parts;
	CHECK(BuildTerrainMeshes(dsf, projection, options, parts) == expected);
	CHECK(expected > 100);
	CHECK(expected < 1000);

	TerrainSurface surface;
	surface.Build(parts);
	const auto covered = [&](const double latitude, const double longitude)
	{
		const Point2 p = projection.ToLocal(latitude, longitude);
		TerrainHit hit;
		return surface.Probe(p.x, p.z, hit);
	};
	CHECK(covered(44.0125, -72.9875));
	CHECK(covered(44.0125, -72.975));		// 2,600 ft (800 m) east of the first ring
	CHECK(covered(44.0625, -72.9375));
	CHECK_FALSE(covered(44.0625, -72.9275));	// 1,800 ft (560 m) east of the second
	CHECK_FALSE(covered(44.04, -72.96));	// Between them
}

// -------------------------------------------------------

TEST_CASE("A ring whose surroundings an area shows already", "[terrain][area]")
{
	const auto square = [](const double x, const double z, const double half) { return std::vector<Point2>{ { x - half, z - half }, { x + half, z - half }, { x + half, z + half }, { x - half, z + half } }; };
	TerrainArea area;
	CHECK_FALSE(area.Covers(square(0.0, 0.0, 100.0), 800.0));
	area.rings = { square(0.0, 0.0, 1000.0) };
	area.margins = { 1600.0 };

	// Within the ring, across its outline, and beyond it by as much as the margins differ
	CHECK(area.Covers(square(0.0, 0.0, 500.0), 800.0));
	CHECK(area.Covers(square(0.0, 0.0, 500.0), 1600.0));
	CHECK(area.Covers(square(1000.0, 0.0, 300.0), 800.0));
	CHECK(area.Covers(square(1500.0, 0.0, 270.0), 800.0));
	CHECK_FALSE(area.Covers(square(1500.0, 0.0, 330.0), 800.0));
	CHECK_FALSE(area.Covers(square(1500.0, 0.0, 270.0), 1600.0));
	CHECK_FALSE(area.Covers(square(5000.0, 0.0, 100.0), 800.0));
	CHECK_FALSE(area.Covers(square(0.0, 0.0, 5000.0), 800.0));		// The area lies in it
	CHECK_FALSE(area.Covers(square(0.0, 0.0, 1000.0), 1600.0));		// The same outline: too close to tell
	CHECK_FALSE(area.Covers({ { 0.0, 0.0 }, { 10.0, 0.0 } }, 0.0));

	// Two rings that only cover it together, and a hollow one it lies in the middle of
	area.rings = { square(-900.0, 0.0, 1000.0), square(900.0, 0.0, 1000.0) };
	area.margins = { 800.0, 800.0 };
	CHECK(area.Covers(square(0.0, 0.0, 50.0), 800.0));
	CHECK(area.Covers({ { -1500.0, -300.0 }, { 1500.0, -300.0 }, { 1500.0, 300.0 }, { -1500.0, 300.0 } }, 780.0));
	area.rings = { { { -5000.0, -5000.0 }, { 5000.0, -5000.0 }, { 5000.0, 5000.0 }, { 100.0, 5000.0 }, { 100.0, 4000.0 }, { 4000.0, 4000.0 }, { 4000.0, -4000.0 },
		{ -4000.0, -4000.0 }, { -4000.0, 4000.0 }, { -100.0, 4000.0 }, { -100.0, 5000.0 }, { -5000.0, 5000.0 } } };
	area.margins = { 1600.0 };
	CHECK_FALSE(area.Covers(square(0.0, 0.0, 200.0), 800.0));
	CHECK_FALSE(area.Covers(square(0.0, 0.0, 4400.0), 800.0));		// Its outline is covered, its middle isn't
	CHECK(area.Covers(square(4300.0, 0.0, 200.0), 800.0));

	// Whatever it covers, every triangle the ring reaches is reached without it
	// (the same rings with every compiler: no library distribution, and never two numbers drawn in one call's arguments)
	std::mt19937 random(20261224);
	const auto between = [&random](const double low, const double high) { return low + (high - low) * (static_cast<double>(random()) / 4294967296.0); };
	const auto place = [&between](const double scale) { return Point2{ between(-3000.0, 3000.0) * scale, between(-3000.0, 3000.0) * scale }; };
	const auto blob = [&](const Point2 &center, const double radius)
	{
		std::vector<Point2> ring;
		const int corners = 3 + static_cast<int>(random() % 9);
		for (int i = 0; i < corners; ++i)
		{
			const double turn = 2.0 * std::numbers::pi * i / corners, out = radius * (0.3 + 0.7 * std::abs(std::sin(between(0.0, 2.0 * std::numbers::pi))));
			ring.push_back({ center.x + out * std::cos(turn), center.z + out * std::sin(turn) });
		}
		return ring;
	};
	int covered = 0, missed = 0, wrong = 0;
	for (int run = 0; run < 400; ++run)
	{
		TerrainArea shown;
		for (int i = 0; i < 1 + run % 3; ++i)
		{
			const Point2 center = place(0.5);
			const double radius = between(850.0, 2300.0);
			shown.rings.push_back(blob(center, radius));
			shown.margins.push_back(run % 2 ? 1600.0 : 800.0);
		}
		TerrainArea added;
		const Point2 center = place(1.0);
		const double radius = between(50.0, 1500.0);
		added.rings = { blob(center, radius) };
		added.margin = 800.0;
		const bool covers = shown.Covers(added.rings.front(), added.margin);
		covered += covers ? 1 : 0;
		bool beyond = false;
		for (int i = 0; i < 300; ++i)
		{
			const Point2 a = place(1.5), b{ a.x + 20.0, a.z }, c{ a.x, a.z + 20.0 };
			beyond |= added.Overlaps(a, b, c) && !shown.Overlaps(a, b, c);
		}
		wrong += covers && beyond ? 1 : 0;
		missed += !covers && !beyond ? 1 : 0;
	}
	CHECK(wrong == 0);
	CHECK(covered > 40);
	CHECK(missed < covered);
}

TEST_CASE("The tiles an area needs, and which part of each", "[terrain][area][tiles]")
{
	const GeoProjection projection(44.47, -73.15);
	const double metersPerDegreeLat = projection.GetMetersPerDegreeLatitude(), metersPerDegreeLon = projection.GetMetersPerDegreeLongitude();
	TerrainArea area;

	SECTION("Inside one tile it is the area's box")
	{
		area.rings = { GeoBox(projection, -73.17, 44.46, -73.13, 44.48) };
		const std::vector<TerrainTileBox> tiles = area.GetTiles(projection);
		REQUIRE(tiles.size() == 1);
		double west, south, east, north;
		area.GetGeoBox(projection, west, south, east, north);
		CheckBox(tiles[0], 44, -74, west, south, east, north);
		CHECK_THAT(tiles[0].west, WithinAbs(-73.17 - 1609.344 / metersPerDegreeLon, 1e-9));
	}

	SECTION("Around a corner of four tiles, south to north and then west to east")
	{
		area.rings = { GeoBox(projection, -73.02, 44.99, -72.97, 45.04) };
		area.margin = 0.0;
		const std::vector<TerrainTileBox> tiles = area.GetTiles(projection);
		REQUIRE(tiles.size() == 4);
		CheckBox(tiles[0], 44, -74, -73.02, 44.99, -73.0, 45.0);
		CheckBox(tiles[1], 44, -73, -73.0, 44.99, -72.97, 45.0);
		CheckBox(tiles[2], 45, -74, -73.02, 45.0, -73.0, 45.04);
		CheckBox(tiles[3], 45, -73, -73.0, 45.0, -72.97, 45.04);
		// The tile's own edges exactly, so that boxes of neighbors meet
		CHECK(tiles[0].east == -73.0);
		CHECK(tiles[1].west == -73.0);
		CHECK(tiles[0].north == 45.0);
		CHECK(tiles[2].south == 45.0);
	}

	SECTION("Areas far apart need nothing between them")
	{
		area.rings = { GeoBox(projection, -73.17, 44.46, -73.13, 44.48), GeoBox(projection, -72.06, 41.32, -72.03, 41.34) };
		area.margin = 100.0;
		area.margins = { 1000.0 };
		const std::vector<TerrainTileBox> tiles = area.GetTiles(projection);
		REQUIRE(tiles.size() == 2);
		CheckBox(tiles[0], 41, -73, -72.06 - 100.0 / metersPerDegreeLon, 41.32 - 100.0 / metersPerDegreeLat, -72.03 + 100.0 / metersPerDegreeLon, 41.34 + 100.0 / metersPerDegreeLat);
		CheckBox(tiles[1], 44, -74, -73.17 - 1000.0 / metersPerDegreeLon, 44.46 - 1000.0 / metersPerDegreeLat, -73.13 + 1000.0 / metersPerDegreeLon, 44.48 + 1000.0 / metersPerDegreeLat);
	}

	SECTION("One box a tile, around everything that reaches it")
	{
		area.rings = { GeoBox(projection, -73.9, 44.1, -73.8, 44.2), GeoBox(projection, -73.3, 44.7, -73.2, 44.8), GeoBox(projection, -73.05, 44.4, -72.95, 44.5) };
		area.margin = 0.0;
		const std::vector<TerrainTileBox> tiles = area.GetTiles(projection);
		REQUIRE(tiles.size() == 2);
		CheckBox(tiles[0], 44, -74, -73.9, 44.1, -73.0, 44.8);
		CheckBox(tiles[1], 44, -73, -73.0, 44.4, -72.95, 44.5);
	}

	SECTION("An edge on a tile's border doesn't need the neighbor")
	{
		// All of tile +44-074, to its very borders: from the ring itself, then from the margin around it
		area.rings = { GeoBox(projection, -74.0, 44.0, -73.0, 45.0) };
		area.margin = 0.0;
		std::vector<TerrainTileBox> tiles = area.GetTiles(projection);
		REQUIRE(tiles.size() == 1);
		CheckBox(tiles[0], 44, -74, -74.0, 44.0, -73.0, 45.0);
		CHECK(tiles[0].west == -74.0);
		CHECK(tiles[0].north == 45.0);

		area.margin = 250.0;
		area.rings = { GeoBox(projection, -74.0 + 250.0 / metersPerDegreeLon, 44.0 + 250.0 / metersPerDegreeLat, -73.0 - 250.0 / metersPerDegreeLon, 45.0 - 250.0 / metersPerDegreeLat) };
		tiles = area.GetTiles(projection);
		REQUIRE(tiles.size() == 1);
		CheckBox(tiles[0], 44, -74, -74.0, 44.0, -73.0, 45.0);

		// Three feet more all around, and all eight neighbors are needed
		area.margin = 251.0;
		tiles = area.GetTiles(projection);
		REQUIRE(tiles.size() == 9);
		CheckBox(tiles[0], 43, -75, -74.0 - 1.0 / metersPerDegreeLon, 44.0 - 1.0 / metersPerDegreeLat, -74.0, 44.0);
		CheckBox(tiles[4], 44, -74, -74.0, 44.0, -73.0, 45.0);
		CheckBox(tiles[5], 44, -73, -73.0, 44.0, -73.0 + 1.0 / metersPerDegreeLon, 45.0);

		// Meters and back don't give a border exactly, wherever the datum is
		Dice dice(43);
		int others = 0;
		for (int i = 0; i < 500; ++i)
		{
			const int latitude = dice.Below(160) - 80, longitude = dice.Below(360) - 180;
			const GeoProjection local(latitude + dice.Between(-0.5, 1.5), longitude + dice.Between(-0.5, 1.5));
			const double around = i % 2 == 0 ? 0.0 : dice.Between(1.0, 3000.0), inLat = around / local.GetMetersPerDegreeLatitude(), inLon = around / local.GetMetersPerDegreeLongitude();
			area.margin = around;
			area.rings = { GeoBox(local, longitude + inLon, latitude + inLat, longitude + 1.0 - inLon, latitude + 1.0 - inLat) };
			tiles = area.GetTiles(local);
			others += tiles.size() == 1 && tiles[0].latitude == latitude && tiles[0].longitude == longitude && tiles[0].east == longitude + 1.0 && tiles[0].south == latitude ? 0 : 1;
		}
		CHECK(others == 0);
	}

	SECTION("A tile only the outline's box reaches isn't needed")
	{
		// A triangle whose long side passes south-west of the corner where the four tiles meet
		area.rings = { GeoRing(projection, { { 44.9, -73.1 }, { 45.05, -73.1 }, { 44.9, -72.9 } }) };
		area.margin = 0.0;
		std::vector<TerrainTileBox> tiles = area.GetTiles(projection);
		REQUIRE(tiles.size() == 3);
		CheckBox(tiles[0], 44, -74, -73.1, 44.9, -73.0, 45.0);
		CheckBox(tiles[1], 44, -73, -73.0, 44.9, -72.9, 44.975);
		CheckBox(tiles[2], 45, -74, -73.1, 45.0, -73.1 + 0.2 / 3.0, 45.05);
		// With a margin a little wider than that corner is away, about 1.2 miles (1.9 km), it is
		area.margin = 2000.0;
		tiles = area.GetTiles(projection);
		REQUIRE(tiles.size() == 4);
		CHECK(tiles[3].latitude == 45);
		CHECK(tiles[3].longitude == -73);
	}

	SECTION("A tile wholly inside an outline is needed whole")
	{
		area.rings = { GeoBox(projection, -75.5, 42.5, -71.5, 46.5) };
		area.margin = 0.0;
		const std::vector<TerrainTileBox> tiles = area.GetTiles(projection);
		REQUIRE(tiles.size() == 25);
		CheckBox(tiles[0], 42, -76, -75.5, 42.5, -75.0, 43.0);
		CheckBox(tiles[12], 44, -74, -74.0, 44.0, -73.0, 45.0);
		CheckBox(tiles[24], 46, -72, -72.0, 46.0, -71.5, 46.5);
	}

	SECTION("Nothing to draw around, nothing needed")
	{
		CHECK(area.GetTiles(projection).empty());
		area.rings = { {}, {} };
		CHECK(area.GetTiles(projection).empty());
		area.rings = { { { std::nan(""), 0.0 }, { 1.0, 0.0 }, { 0.0, 1.0 } } };
		CHECK(area.GetTiles(projection).empty());

		// A single point stands on terrain all the same, and its box isn't empty (an empty one reads the whole tile)
		area.rings = { { projection.ToLocal(44.2, -73.4) } };
		area.margin = 0.0;
		const std::vector<TerrainTileBox> tiles = area.GetTiles(projection);
		REQUIRE(tiles.size() == 1);
		CHECK(tiles[0].latitude == 44);
		CHECK(tiles[0].longitude == -74);
		CHECK(tiles[0].west < -73.4);
		CHECK(tiles[0].east > -73.4);
		CHECK(tiles[0].south < 44.2);
		CHECK(tiles[0].north > 44.2);
		CHECK((tiles[0].north - tiles[0].south) * metersPerDegreeLat < 0.01);
	}
}

TEST_CASE("Tiles south of the equator, across the 180th meridian and at the poles", "[terrain][area][tiles]")
{
	TerrainArea area;
	area.margin = 0.0;

	// Sao Paulo: tiles are named after their south-west corner
	const GeoProjection saoPaulo(-23.435, -46.473);
	area.rings = { GeoBox(saoPaulo, -46.5, -23.45, -46.45, -23.42) };
	std::vector<TerrainTileBox> tiles = area.GetTiles(saoPaulo);
	REQUIRE(tiles.size() == 1);
	CheckBox(tiles[0], -24, -47, -46.5, -23.45, -46.45, -23.42);

	// Greenwich and the equator
	const GeoProjection zero(0.0, 0.0);
	area.rings = { GeoBox(zero, -0.1, -0.2, 0.3, 0.4) };
	tiles = area.GetTiles(zero);
	REQUIRE(tiles.size() == 4);
	CheckBox(tiles[0], -1, -1, -0.1, -0.2, 0.0, 0.0);
	CheckBox(tiles[3], 0, 0, 0.0, 0.0, 0.3, 0.4);

	// Taveuni, Fiji, seen from either side of the meridian
	for (const double datum : { 179.9, -179.9 })
	{
		INFO("datum at longitude " << datum);
		const GeoProjection taveuni(-16.8, datum);
		area.rings = { GeoBox(taveuni, 179.95, -16.85, -179.96, -16.75) };
		tiles = area.GetTiles(taveuni);
		REQUIRE(tiles.size() == 2);
		CheckBox(tiles[0], -17, -180, -180.0, -16.85, -179.96, -16.75);
		CheckBox(tiles[1], -17, 179, 179.95, -16.85, 180.0, -16.75);
	}

	// The pole is where the globe ends, and a margin beyond reason goes around it once
	const GeoProjection north(89.99, 10.0);
	area.rings = { { { 0.0, 0.0 }, { 1.0, 0.0 }, { 1.0, -2000.0 }, { 0.0, -2000.0 } } };
	tiles = area.GetTiles(north);
	REQUIRE(tiles.size() == 1);
	CheckBox(tiles[0], 89, 10, 10.0, 89.99, 10.0 + 1.0 / north.GetMetersPerDegreeLongitude(), 90.0);
	area.margin = 1e9;
	CHECK(area.GetTiles(north).size() == 180 * 360);
}

TEST_CASE("Every place within an area's margin is in the box of its tile", "[terrain][area][tiles]")
{
	Dice dice(41);
	int outside = 0, bad = 0, several = 0;
	for (int round = 0; round < 60; ++round)
	{
		const GeoProjection projection(dice.Between(-60.0, 60.0), dice.Between(-179.0, 179.0));
		TerrainArea area;
		for (int r = 0; r < 3; ++r)
		{
			area.rings.push_back(Star(dice, { dice.Between(-120000.0, 120000.0), dice.Between(-120000.0, 120000.0) }, std::pow(10.0, dice.Between(2.0, 5.0)), 3 + dice.Below(20)));
			area.margins.push_back(dice.Between(0.0, 20000.0));
		}
		const std::vector<TerrainTileBox> tiles = area.GetTiles(projection);
		several += tiles.size() > 1 ? 1 : 0;
		for (size_t i = 0; i < tiles.size(); ++i)
		{
			const TerrainTileBox &tile = tiles[i];
			bad += tile.west < tile.east && tile.south < tile.north && tile.west >= tile.longitude && tile.east <= tile.longitude + 1 && tile.south >= tile.latitude && tile.north <= tile.latitude + 1 ? 0 : 1;
			bad += i > 0 && std::pair(tiles[i - 1].latitude, tiles[i - 1].longitude) >= std::pair(tile.latitude, tile.longitude) ? 1 : 0;
		}
		for (int i = 0; i < 300; ++i)
		{
			// A place on the way from a ring's middle to an edge (stars hold those), up to the margin farther
			const size_t r = static_cast<size_t>(dice.Below(3)), k = static_cast<size_t>(dice.Below(static_cast<int>(area.rings[r].size())));
			const Point2 &a = area.rings[r][k], &b = area.rings[r][(k + 1) % area.rings[r].size()];
			const double t = dice.Between(0.0, 1.0), angle = dice.Between(0.0, 2.0 * PI), away = area.margins[r] * dice.Between(0.0, 1.0);
			double latitude, longitude;
			projection.ToGeo({ a.x + (b.x - a.x) * t + away * std::cos(angle), a.z + (b.z - a.z) * t + away * std::sin(angle) }, latitude, longitude);
			outside += std::ranges::any_of(tiles, [&](const TerrainTileBox &tile)
			{
				return longitude >= tile.west - 1e-9 && longitude <= tile.east + 1e-9 && latitude >= tile.south - 1e-9 && latitude <= tile.north + 1e-9;
			}) ? 0 : 1;
		}
	}
	CHECK(outside == 0);
	CHECK(bad == 0);
	CHECK(several > 30);
}

// -------------------------------------------------------

TEST_CASE("Rays, places and new heights over a Global Scenery tile", "[terrain][surface][xplane-install]")
{
	fs::path tile;
	for (const fs::path &root : SceneryEditorX::VFS::FindXPlaneInstalls(12))
	{
		const fs::path found = root / "Global Scenery" / "X-Plane 12 Global Scenery" / "Earth nav data" / "+40-080" / "+44-074.dsf";
		if (fs::exists(found))
		{
			tile = found;
			break;
		}
	}
	if (tile.empty())
	{
		WARN("No X-Plane 12 Global Scenery tile +44-074 found: skipped");
		return;
	}

	// Burlington, Vermont, to 12 miles (19 km) around: the airport, the city, Lake Champlain and the hills
	const GeoProjection projection(44.4719, -73.1533);
	TerrainBuildOptions build;
	build.area.rings = { { { 0.0, 0.0 } } };
	build.area.margin = 19312.0;
	build.waterCellSize = 64.0;
	const std::vector<TerrainTileBox> tiles = build.area.GetTiles(projection);
	const auto here = std::ranges::find_if(tiles, [](const TerrainTileBox &box) { return box.latitude == 44 && box.longitude == -74; });
	REQUIRE(here != tiles.end());
	DsfReadOptions options;
	options.overlays = false;
	options.terrain = true;
	options.rasters = true;
	options.areaWest = here->west;
	options.areaSouth = here->south;
	options.areaEast = here->east;
	options.areaNorth = here->north;
	DsfFile dsf;
	std::string error;
	REQUIRE(LoadDsf(tile, dsf, options, &error));
	std::vector<TerrainMeshPart> parts;
	REQUIRE(BuildTerrainMeshes(dsf, projection, build, parts) > 10000);

	TerrainSurface surface;
	surface.Build(parts);
	const RayLoop loop(parts);
	REQUIRE(surface.GetTriangleCount() == loop.parts.size());
	for (const auto &[kind, rays] : MakeRays(51, loop, -15000.0, 15000.0, 1000.0))
	{
		INFO("rays " << kind);
		Tally tally;
		for (size_t i = 0; i < 60; ++i)
			CheckRay(surface, loop, rays[i], tally);
		CHECK(tally.hits > 5);
	}

	// The ground under the airport is an airport's, not a border or water
	TerrainHit hit;
	REQUIRE(surface.Probe(0.0, 0.0, hit));
	CHECK(parts[hit.part].definition.find("apt") != std::string::npos);
	CHECK_FALSE(parts[hit.part].overlay);

	std::vector<TerrainMeshPart> raised = parts;
	for (TerrainMeshPart &part : raised)
	{
		for (TerrainVertex &vertex : part.vertices)
			vertex.y += 0.01f * std::max(0.0f, 2000.0f - std::hypot(vertex.x, vertex.z));
	}
	TerrainSurface fresh;
	fresh.Build(raised);
	REQUIRE(surface.SetHeights(raised));
	CHECK(CountDifferences(surface, fresh, 3000.0) == 0);
}

// -------------------------------------------------------
