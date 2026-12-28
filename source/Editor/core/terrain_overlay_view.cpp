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
 * terrain_overlay_view.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "terrain_overlay_view.h"
#include "editor_project.h"
#include "lighting_editor.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <memory>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/project/project_document.h>
#include <SceneryEditorX/renderer/renderer.h>
#include <SceneryEditorX/scene/mesh.h>
#include <SceneryEditorX/xplane/xp_airport_scene.h>
#include <SceneryEditorX/xplane/xp_terrain_scene.h>

// The overlay's mesh has every triangle of the terrain: keep making it optimized in MSVC debug builds too
#if defined(_MSC_VER) && !defined(__clang__) && !defined(NDEBUG)
#pragma optimize("gt", on)
#endif

// -------------------------------------------------------

namespace SceneryEditorX::TerrainOverlayView
{
	using namespace XPlane;

	namespace
	{
		constexpr const char *LOG_TAG = "Terrain";
		constexpr double METERS_PER_FOOT = 0.3048;

		struct State
		{
			Ref<Mesh> mesh;
			std::vector<LandClass> landClasses;
			float lowFeet = 0.0f;
			float highFeet = 1000.0f;
			float changeFeet = 10.0f;

			// What the mesh was made of
			uint64_t generation = ~0ull;
			std::string layer;				// The one layer the changes are of; empty for all of them
			uint64_t revision = 0;			// and the project's, which has the layer
			bool shown = false;
		};

		State &S()
		{
			static State state;
			return state;
		}

		constexpr const char *NO_LAYER = "-";		// Changes of the selected layer, without one

		/** @brief One layer's part in the height of a place: what it does to the ground the layers below it leave. */
		struct LayerChange
		{
			TerrainHeightStack below;
			TerrainHeightStack layer;		// Empty for a layer that does nothing: hidden, or gone
			GeoProjection frame;
			double west = 0.0, south = 0.0, east = 0.0, north = 0.0;	// Of the layer's edits

			[[nodiscard]] bool Covers(const double latitude, const double longitude) const
			{
				return !layer.IsEmpty() && latitude >= south && latitude <= north && longitude >= west && longitude <= east;
			}
		};

		/** @brief Null for the changes of all layers together. */
		std::unique_ptr<LayerChange> MakeLayerChange(const std::string &layerId)
		{
			if (layerId.empty())
				return nullptr;
			auto change = std::make_unique<LayerChange>();
			const ProjectFile::ProjectDocument *document = EditorProjects::GetDocument();
			if (!document)
				return change;
			change->frame = SceneAirports::IsLoaded() ? SceneAirports::GetProjection() : EditorProjects::GetProjection();
			for (const ProjectFile::TerrainEditArea &area : document->GetProject().terrainAreas)
			{
				for (const ProjectFile::TerrainLayer &entry : area.layers)
				{
					if (entry.id == layerId)
					{
						if (!entry.hidden)
							change->layer.Add(entry.heights);
						if (!change->layer.GetBounds(change->west, change->south, change->east, change->north))
							change->layer = {};
						return change;
					}
					if (!entry.hidden)
						change->below.Add(entry.heights);
				}
			}
			return change;
		}

		/** @brief How much higher a vertex is than it was, or how much of that one layer does. */
		float GetChange(const TerrainVertex &vertex, const float before, const LayerChange *of)
		{
			if (!of)
				return vertex.y - before;
			double latitude = 0.0, longitude = 0.0;
			of->frame.ToGeo({ vertex.x, vertex.z }, latitude, longitude);
			if (!of->Covers(latitude, longitude))
				return 0.0f;
			const double old = before + SceneTerrain::GetDatumElevation() + GetTerrainCurvatureDrop(vertex.x, vertex.z);
			if (vertex.y == before)
			{
				// Either the layers cancel each other here, or it is on the shore of the tile next to it, which none of them moves
				const std::shared_ptr<const TerrainHeightStack> &all = SceneTerrain::GetEdits().heights;
				if (!all || std::abs(all->At(longitude, latitude).Apply(old) - old) > 0.001)
					return 0.0f;
			}
			const double ground = of->below.At(longitude, latitude).Apply(old);
			return static_cast<float>(of->layer.At(longitude, latitude).Apply(ground) - ground);
		}

		/** @brief The next of 1, 2, 5, 10, 20, 50 ... feet that a change fits in; 10 without one. */
		float GetChangeScale(const double feet)
		{
			if (!(feet > 0.0) || !std::isfinite(feet))
				return 10.0f;
			const double power = std::pow(10.0, std::floor(std::log10(std::max(feet, 1.0))));
			for (const double step : { 1.0, 2.0, 5.0 })
			{
				if (feet <= step * power * 1.001)		// A layer's +20 ft reads as 20, whatever its heights are rounded to
					return static_cast<float>(step * power);
			}
			return static_cast<float>(10.0 * power);
		}

		void MakeMesh(const std::string &layerId)
		{
			State &s = S();
			const auto start = std::chrono::steady_clock::now();
			const std::vector<TerrainMeshPart> &parts = SceneTerrain::GetParts();
			const std::unique_ptr<LayerChange> of = MakeLayerChange(layerId);

			size_t triangles = 0;
			for (const TerrainMeshPart &part : parts)
				triangles += part.overlay ? 0 : part.indices.size() / 3;
			std::vector<Vertex_PosTexNorTan> vertices;
			std::vector<uint32_t> indices(triangles * 3);
			vertices.reserve(triangles * 3);
			for (size_t i = 0; i < indices.size(); ++i)
				indices[i] = static_cast<uint32_t>(i);

			// Corners at the water's edge, which no layer moves
			std::vector<std::pair<float, float>> shore;
			for (const TerrainMeshPart &part : parts)
			{
				if (!of || !part.water || part.overlay)
					continue;
				for (const TerrainVertex &vertex : part.vertices)
					shore.emplace_back(vertex.x, vertex.z);
			}
			std::ranges::sort(shore);
			const auto isAtWater = [&shore](const TerrainVertex &vertex) { return std::ranges::binary_search(shore, std::pair(vertex.x, vertex.z)); };

			std::map<std::string, LandClass> classes;
			double low = 1.0e9, high = -1.0e9, largestChange = 0.0;
			for (size_t p = 0; p < parts.size(); ++p)
			{
				const TerrainMeshPart &part = parts[p];
				if (part.overlay || part.indices.empty())
					continue;		// Border patches lie on the base's triangles
				LandClass *landClass = nullptr;
				float color = -1.0f;
				if (!part.water)
				{
					landClass = &classes[part.definition];
					if (landClass->definition.empty())
					{
						landClass->definition = part.definition;
						landClass->color = GetLandClassColor(part.definition);
					}
					const auto channel = [](const float value) { return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f)); };
					color = PackColor(channel(landClass->color.r), channel(landClass->color.g), channel(landClass->color.b));
				}
				const std::vector<float> &unedited = SceneTerrain::GetUneditedHeights(p);
				for (size_t i = 0; i + 2 < part.indices.size(); i += 3)
				{
					const TerrainVertex *corners[3];
					for (size_t k = 0; k < 3; ++k)
						corners[k] = &part.vertices[part.indices[i + k]];
					const Vec3 a(corners[0]->x, corners[0]->y, corners[0]->z), b(corners[1]->x, corners[1]->y, corners[1]->z), c(corners[2]->x, corners[2]->y, corners[2]->z);
					Vec3 normal = xMath::Cross(b - a, c - a);
					const float length = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
					if (landClass)
						landClass->squareMeters += 0.5 * std::abs(normal.y);
					normal = length > 0.0f ? normal * ((normal.y < 0.0f ? -1.0f : 1.0f) / length) : Vec3(0.0f, 1.0f, 0.0f);
					for (size_t k = 0; k < 3; ++k)
					{
						const TerrainVertex &corner = *corners[k];
						const float height = unedited.empty() ? corner.y : unedited[part.indices[i + k]];
						const float change = part.water || (of && isAtWater(corner)) ? 0.0f : GetChange(corner, height, of.get());
						largestChange = std::max(largestChange, static_cast<double>(std::abs(change)));
						vertices.emplace_back(Vec3(corner.x, corner.y, corner.z), Vec2(change, part.water ? std::max(corner.t, 0.0f) : -1.0f), normal,
							Vec3(color, static_cast<float>(k), 0.0f));
						if (!part.water)
						{
							const double elevation = corner.y + GetTerrainCurvatureDrop(corner.x, corner.z);
							low = std::min(low, elevation);
							high = std::max(high, elevation);
						}
					}
				}
			}

			s.changeFeet = GetChangeScale(largestChange > TERRAIN_OVERLAY_LEAST_CHANGE ? largestChange / METERS_PER_FOOT : 0.0);
			s.landClasses.clear();
			for (auto &[definition, landClass] : classes)
				s.landClasses.push_back(std::move(landClass));
			std::ranges::stable_sort(s.landClasses, std::ranges::greater{}, &LandClass::squareMeters);
			if (high >= low)
			{
				// Round numbers that are easy to read off the legend
				const double datum = SceneTerrain::GetDatumElevation();
				low = (low + datum) / METERS_PER_FOOT;
				high = (high + datum) / METERS_PER_FOOT;
				const double step = high - low > 2000.0 ? 100.0 : 10.0;
				s.lowFeet = static_cast<float>(std::floor(low / step) * step);
				s.highFeet = static_cast<float>(std::max(std::ceil(high / step) * step, s.lowFeet + step));
			}

			s.mesh.Reset();
			if (vertices.empty())
				return;
			s.mesh = CreateRef<Mesh>();
			s.mesh->SetFlags(0);
			s.mesh->SetResourceName("Terrain overlay");
			uint32_t subMesh = 0;
			s.mesh->AddGeometry(vertices, indices, false, &subMesh);
			s.mesh->CreateGpuBuffers();
			EDITOR_INFO_TAG(LOG_TAG, "Terrain overlay: {} triangles, {} land classes in {:.0f} ms", triangles, s.landClasses.size(),
				std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
		}
	}

	void Update(const EditorTerrain::View &view, const ProjectFile::TerrainLayer *layer)
	{
		State &s = S();
		if (!view.overlay.IsAny() || !SceneTerrain::IsLoaded() || LightingEditor::IsActive())
		{
			if (s.shown)
				Renderer::SetTerrainOverlay(nullptr, {});
			const float low = s.lowFeet, high = s.highFeet, change = s.changeFeet;
			s = State();
			s.lowFeet = low;
			s.highFeet = high;
			s.changeFeet = change;
			return;
		}
		// The terrain before the edits has no changes, of any layer
		const std::string changesOf = !view.overlay.changes || !view.changesOfLayer || view.original ? std::string() : layer ? layer->id : NO_LAYER;
		const ProjectFile::ProjectDocument *document = EditorProjects::GetDocument();
		const uint64_t revision = !changesOf.empty() && document ? document->GetTerrainRevision() : 0;
		if (s.generation != SceneTerrain::GetGeneration() || s.layer != changesOf || s.revision != revision)
		{
			s.generation = SceneTerrain::GetGeneration();
			s.layer = changesOf;
			s.revision = revision;
			MakeMesh(changesOf);
		}
		TerrainOverlaySettings settings = view.overlay;
		settings.datumElevationM = SceneTerrain::GetDatumElevation();
		settings.changeFeet = s.changeFeet;
		if (view.fitElevation)
		{
			settings.elevationLowFeet = s.lowFeet;
			settings.elevationHighFeet = s.highFeet;
		}
		Renderer::SetTerrainOverlay(s.mesh, settings);
		s.shown = true;
	}

	void Shutdown()
	{
		Renderer::SetTerrainOverlay(nullptr, {});
		S() = State();
	}

	const std::vector<LandClass> &GetLandClasses()
	{
		return S().landClasses;
	}

	void GetElevationRange(float &lowFeet, float &highFeet)
	{
		lowFeet = S().lowFeet;
		highFeet = S().highFeet;
	}

	float GetChangeRange()
	{
		return S().changeFeet;
	}

	TerrainOverlayColor GetLandClassColor(const std::string &definition)
	{
		// The hue from the name, so a class keeps its color from place to place; two rings of brightness tell more of them apart
		uint32_t hash = 2166136261u;
		for (const char character : definition)
			hash = (hash ^ static_cast<uint8_t>(character)) * 16777619u;
		hash ^= hash >> 15;
		const float hue = static_cast<float>(hash % 360u) / 60.0f;
		const float value = (hash / 360u) % 2u ? 0.95f : 0.65f, saturation = (hash / 720u) % 2u ? 0.75f : 0.5f;
		const float chroma = value * saturation, x = chroma * (1.0f - std::abs(std::fmod(hue, 2.0f) - 1.0f)), rest = value - chroma;
		constexpr int R = 0, G = 1, B = 2;
		float rgb[3] = {};
		static constexpr int ORDER[6][2] = { { R, G }, { G, R }, { G, B }, { B, G }, { B, R }, { R, B } };
		const int sector = std::clamp(static_cast<int>(hue), 0, 5);
		rgb[ORDER[sector][0]] = chroma;
		rgb[ORDER[sector][1]] = x;
		return { rgb[R] + rest, rgb[G] + rest, rgb[B] + rest };
	}

	double GetWaterDepth(const TerrainMeshPart &part, const uint32_t triangle, const double x, const double z)
	{
		const size_t i = static_cast<size_t>(triangle) * 3;
		if (i + 2 >= part.indices.size())
			return 0.0;
		const TerrainVertex &a = part.vertices[part.indices[i]], &b = part.vertices[part.indices[i + 1]], &c = part.vertices[part.indices[i + 2]];
		const double det = (static_cast<double>(b.z) - c.z) * (static_cast<double>(a.x) - c.x) + (static_cast<double>(c.x) - b.x) * (static_cast<double>(a.z) - c.z);
		if (std::abs(det) < 1e-12)
			return std::max(0.0f, a.t);
		const double u = std::clamp(((static_cast<double>(b.z) - c.z) * (x - c.x) + (static_cast<double>(c.x) - b.x) * (z - c.z)) / det, 0.0, 1.0);
		const double v = std::clamp(((static_cast<double>(c.z) - a.z) * (x - c.x) + (static_cast<double>(a.x) - c.x) * (z - c.z)) / det, 0.0, 1.0 - u);
		return std::max(0.0, u * a.t + v * b.t + (1.0 - u - v) * c.t);
	}
}

// -------------------------------------------------------
