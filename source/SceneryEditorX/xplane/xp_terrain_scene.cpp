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
 * xp_terrain_scene.cpp
 * -------------------------------------------------------
 * Created: 22/10/2026
 * -------------------------------------------------------
 */
#include "xp_terrain_scene.h"
#include "xp_7z.h"
#include "xp_assets.h"
#include "xp_base_mesh.h"
#include "xp_library_manager.h"
#include "xp_overlay_scene.h"
#include "xp_overlay_shading.h"
#include "xp_terrain.h"
#include "xp_terrain_shift.h"
#include "xp_texture_loader.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <atomic>
#include <cctype>
#include <future>
#include <memory>
#include <map>
#include <set>
#include <utility>
#include <SceneryEditorX/core/threading/worker_loop.h>
#include <SceneryEditorX/environment/environment.h>
#include <SceneryEditorX/environment/season_model.h>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/renderer/renderer.h>
#include <SceneryEditorX/renderer/vulkan/enums.h>
#include <SceneryEditorX/scene/components/component_sets.h>
#include <SceneryEditorX/scene/components/renderable.h>
#include <SceneryEditorX/scene/entity.h>
#include <SceneryEditorX/scene/material.h>
#include <SceneryEditorX/scene/mesh.h>
#include <SceneryEditorX/scene/scene.h>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		namespace fs = std::filesystem;

		constexpr const char *LOG_TAG = "XPlaneTerrain";
		constexpr int MAX_DEPTH = 16;
		constexpr float DEFAULT_LIT_NITS = 33.0f;		// LIT terrain without LUMINANCE (lighting/scenery_ref_nts in 12.4.4)
		// ASSUMPTIONS until Phase 16 calibrates them: where the composite mask is half in, and the half width of its fade
		constexpr float COMPOSITE_CENTER = 0.5f;
		constexpr float COMPOSITE_HALF_WIDTH = 0.12f;
		// X-Plane 12's open water colour and clarity when the tile has no water map (Resources/bitmaps/world/water/any.png):
		// 13, 32, 51, 191
		constexpr float WATER_SRGB[3] = { 13.0f / 255.0f, 32.0f / 255.0f, 51.0f / 255.0f };
		constexpr float WATER_CLARITY = 191.0f / 255.0f;

		/* @brief xp_terrain.slang flags. */
		enum TerrainFlag : uint32_t
		{
			FlagBorder = 1u << 0,
			FlagCompositeBorder = 1u << 1,
			FlagComposite = 1u << 2,
			FlagHill = 1u << 3,
			FlagCliff = 1u << 4,
			FlagLit = 1u << 5,
			FlagFar = 1u << 6,
			FlagTiled = 1u << 7,
			FlagNoise = 1u << 8,
			FlagMeshUv = 1u << 9,		// Not PROJECTED: the base texture is mapped by the patch's s / t (orthophotos)
			FlagClampBase = 1u << 10	// BASE_TEX_NOWRAP on terrain that isn't PROJECTED: the photo is clamped to its patch
		};

		/**
		 * @brief Whether the drawn part of this terrain material has a companion vertex after each vertex holding its border
		 * s / t: the same test as xp_terrain_border_uv_follows in xp_terrain.slang, made on the flags the shader reads, so
		 * the mesh and the vertex stage can't disagree (a border flag dropped for a missing mask drops the companions too).
		 * @param material A material from MakeTerrainMaterial.
		 * @return True for the overlay of terrain that isn't PROJECTED, with its border mask.
		 */
		bool BorderUvFollows(const MaterialAsset &material)
		{
			constexpr uint32_t both = FlagBorder | FlagMeshUv;
			const auto flags = static_cast<uint32_t>(material.GetProperty(MaterialProperty::XpTerrainFlags));
			return material.GetProperty(MaterialProperty::Terrain) != 0.0f && (flags & both) == both;
		}

		float SrgbToLinear(const float value)
		{
			return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
		}

		struct TerrainType
		{
			bool loaded = false;
			TerrainAsset asset;
			fs::path file;
			std::vector<std::pair<PolygonDecal, fs::path>> decals;	// Rows and DECAL_LIB rows, with the file they're relative to
		};

		/**
		 * @brief The airport's grounds rasterized once (5 m cells, scanlines even-odd over every ring), so the hundreds of
		 * thousands of trees and tiles a mile of autogen tests aren't each run against the boundary's rings.
		 */
		struct GroundsMask
		{
			double minX = 0.0, minZ = 0.0;
			double cell = 5.0;
			int width = 0, height = 0;
			std::vector<uint8_t> cells;

			void Build(const std::vector<std::vector<Point2>> &rings)
			{
				*this = GroundsMask();
				Bounds2 bounds;
				for (const std::vector<Point2> &ring : rings)
				{
					if (ring.size() >= 3)
						bounds.Add(GetBounds(ring));
				}
				if (!bounds.valid)
					return;
				minX = bounds.minX;
				minZ = bounds.minZ;
				width = static_cast<int>(std::ceil((bounds.maxX - minX) / cell)) + 1;
				height = static_cast<int>(std::ceil((bounds.maxZ - minZ) / cell)) + 1;
				cells.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
				std::vector<double> crossings;
				for (int row = 0; row < height; ++row)
				{
					const double z = minZ + (row + 0.5) * cell;
					crossings.clear();
					for (const std::vector<Point2> &ring : rings)
					{
						if (ring.size() < 3)
							continue;
						for (size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++)
						{
							if ((ring[i].z > z) != (ring[j].z > z))
								crossings.push_back(ring[i].x + (ring[j].x - ring[i].x) * (z - ring[i].z) / (ring[j].z - ring[i].z));
						}
					}
					std::ranges::sort(crossings);
					for (size_t k = 0; k + 1 < crossings.size(); k += 2)
					{
						const int from = std::max(0, static_cast<int>(std::ceil((crossings[k] - minX) / cell - 0.5)));
						const int to = std::min(width - 1, static_cast<int>(std::floor((crossings[k + 1] - minX) / cell - 0.5)));
						for (int column = from; column <= to; ++column)
							cells[static_cast<size_t>(row) * static_cast<size_t>(width) + static_cast<size_t>(column)] = 1;
					}
				}
			}

			[[nodiscard]] bool Contains(const Point2 &p) const
			{
				if (cells.empty())
					return false;
				const int column = static_cast<int>(std::floor((p.x - minX) / cell)), row = static_cast<int>(std::floor((p.z - minZ) / cell));
				return column >= 0 && row >= 0 && column < width && row < height && cells[static_cast<size_t>(row) * static_cast<size_t>(width) + static_cast<size_t>(column)] != 0;
			}
		};

		/* @brief A tile's own scenery in the area (its base mesh DSF's overlay placements), filtered once at load. */
		struct SceneryTile
		{
			int lat = 0, lon = 0;
			fs::path file;
			DsfFile dsf;							// Placements and definitions only (no terrain, no rasters)
			std::vector<DsfExclusion> exclusions;	// Of the higher-priority overlays of the tile
			uint32_t excluded = 0;
			uint32_t unsupported = 0;
		};

		/** @brief A tile of the terrain as it was read, kept for the height edits: its patches and the rasters they need. */
		struct TerrainTile
		{
			int lat = 0, lon = 0;
			fs::path file;
			DsfFile dsf;
			TerrainShore borderShore;		// Its water's corners on its edges, which the tiles next to it must not move either
		};

		/** @brief What shows one of the terrain's parts. */
		struct DrawnPart
		{
			size_t part = 0;
			uint32_t subMesh = 0;
			uint64_t entity = 0;
			bool companions = false;		// Every vertex is followed by its companion with the border mask's s / t
		};

		/* @brief DSF files read ahead, unpacked, by path: Load() reads them from here instead of the disk. */
		using ReadAhead = std::map<fs::path, std::shared_ptr<const std::vector<uint8_t>>>;

		struct State
		{
			uint64_t root = 0;
			std::vector<uint64_t> parts;
			Ref<Mesh> mesh;
			std::map<std::string, Ref<MaterialAsset>> materials;
			std::map<std::string, Ref<ImageResource>> textures;
			TerrainSurface surface;
			GeoProjection projection;
			std::string areaKey;
			std::string failedKey;							// The key of the last load when it came to nothing
			bool failedBroke = false;						// ... because of an error, not because there is nothing to load
			std::array<bool, 3> failedArt = {};				// ... with this of the tile's scenery wanted: GetWantedArt()
			double datumElevation = 0.0;
			double fallbackElevation = 0.0;					// Load()'s, for loading again in another season
			uint8_t season = 0;								// The library season the art was resolved for
			uint64_t generation = 0;
			uint64_t sourceGeneration = 0;
			SceneTerrain::Stats stats;
			ReadAhead readAhead;							// ReadSeasonRasters()' files, for the next Load()

			// The tile's scenery
			std::string name;
			TerrainArea area;
			std::vector<std::vector<Point2>> grounds;		// The airport's boundary rings
			GroundsMask groundsMask;
			std::vector<SceneryTile> sceneryTiles;
			std::unique_ptr<OverlayScene> scenery;
			bool sceneryShown = false;
			bool sceneryAutogen = false;					// What the scenery was built with
			bool sceneryTrees3d = false;

			// Water parts (plan Phase 11): X-Plane's water (Renderer::Pass_Water) or, with the water switch off, the flat
			// surface of Phase 10
			struct WaterPart
			{
				uint64_t entity = 0;
				Ref<MaterialAsset> water;
				Ref<MaterialAsset> flat;
			};
			std::vector<WaterPart> waterParts;
			bool waterShown = true;							// Which of the two the parts have

			// Height edits: the terrain is built from the tiles again with other heights, on the same triangles
			TerrainEdits edits;
			std::vector<TerrainTile> tiles;
			TerrainBuildOptions build;						// What the parts were built with; its area holds the edit areas too
			std::vector<TerrainMeshPart> builtParts;		// What the surface was built from
			std::vector<size_t> partTiles;					// The tile of each
			std::vector<std::vector<float>> uneditedHeights;	// Per part, y of its vertices without the edits; empty where they are the same
			std::vector<DrawnPart> drawnParts;
			TerrainArea sceneryArea;						// Where the tile's scenery is drawn
			bool sceneryLimited = false;					// Not in the edit areas, which are too large for it
			std::vector<void (*)(const TerrainShift &)> shiftListeners;
		};

		State &GetState()
		{
			static State state;
			return state;
		}

		entt::registry *GetRegistry()
		{
			Scene *scene = Scene::GetActive();
			return scene ? &scene->GetRegistry() : nullptr;
		}

		entt::entity FindHandle(entt::registry &registry, const uint64_t id)
		{
			if (id == 0)
				return entt::null;
			const Entity entity = Scene::TryGetEntityWithUUID(UUID(id));
			const entt::entity handle = entity ? static_cast<entt::entity>(entity) : entt::null;
			return registry.valid(handle) ? handle : entt::null;
		}

		uint64_t GetId(entt::registry &registry, const entt::entity handle)
		{
			const IDComponent *id = registry.try_get<IDComponent>(handle);
			return id ? static_cast<uint64_t>(id->pID) : 0;
		}

		void Attach(entt::registry &registry, const entt::entity child, const entt::entity parent)
		{
			const UUID parentId = registry.get<IDComponent>(parent).pID;
			const UUID childId = registry.get<IDComponent>(child).pID;
			registry.get<RelationshipComponent>(child).pParentHandle = parentId;
			registry.get<RelationshipComponent>(parent).pChildren.push_back(childId);
			Scene::MarkStructureChanged();
			Scene::ParentChanged(child);	// under a hidden parent, it is hidden too
		}

		/** @brief A key for "the same terrain": frame, area rings and their margins, whose exported tiles are passed over, library and season. */
		std::string MakeAreaKey(const GeoProjection &projection, const TerrainArea &area, const std::string &project)
		{
			char text[128];
			std::snprintf(text, sizeof(text), "%.7f,%.7f|", projection.GetDatumLatitude(), projection.GetDatumLongitude());
			std::string key = text + project + "|";
			for (size_t ring = 0; ring < area.rings.size(); ++ring)
			{
				std::snprintf(text, sizeof(text), "%.1f:", area.GetMargin(ring));
				key += text;
				for (const Point2 &p : area.rings[ring])
				{
					std::snprintf(text, sizeof(text), "%.1f,%.1f;", p.x, p.z);
					key += text;
				}
				key += "|";
			}
			return key + "#" + std::to_string(LibraryManager::GetGeneration()) + "#s" + std::to_string(LibraryManager::GetSeason());
		}

		/** @brief Twice the area of a ring, whichever way around it goes. */
		double TwiceAreaOf(const std::vector<Point2> &ring)
		{
			double twice = 0.0;
			for (size_t i = 0; i < ring.size(); ++i)
			{
				const Point2 &p = ring[i], &q = ring[(i + 1) % ring.size()];
				twice += p.x * q.z - q.x * p.z;
			}
			return std::abs(twice);
		}

		/**
		 * @brief An area with the edit areas added, each with its own margin. Those whose surroundings the others show already
		 * are left out: drawing, reshaping or removing them doesn't load the terrain again.
		 */
		TerrainArea AddEditAreas(const TerrainArea &area, const std::vector<TerrainRing> &edits, const GeoProjection &projection)
		{
			TerrainArea all = area;
			all.margins.clear();
			for (size_t ring = 0; ring < area.rings.size(); ++ring)
				all.margins.push_back(area.GetMargin(ring));
			std::vector<std::vector<Point2>> added;
			for (const TerrainRing &edit : edits)
			{
				if (edit.size() < 3)
					continue;
				std::vector<Point2> &ring = added.emplace_back();
				for (const auto &[latitude, longitude] : edit)
					ring.push_back(projection.ToLocal(latitude, longitude));
			}
			std::ranges::stable_sort(added, std::ranges::greater(), TwiceAreaOf);
			for (std::vector<Point2> &ring : added)
			{
				if (all.Covers(ring, SceneTerrain::EDIT_AREA_MARGIN))
					continue;
				all.rings.push_back(std::move(ring));
				all.margins.push_back(SceneTerrain::EDIT_AREA_MARGIN);
			}
			return all;
		}

		/* @brief "spring" ... "winter" for a library season bit, "unseasoned" for none. */
		std::string SeasonArtName(const uint8_t bits)
		{
			for (uint8_t s = 0; s < 4; ++s)
			{
				const Environment::Season season = static_cast<Environment::Season>(s);
				if (bits == Environment::GetSeasonBit(season))
				{
					std::string name = Environment::GetSeasonName(season);
					name[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(name[0])));
					return name;
				}
			}
			return "unseasoned";
		}

		/**
		 * @brief The DSF holding a tile's base mesh: the first of its files (FindTileFiles) that isn't an overlay. Reads it
		 * with terrain and rasters (limited to the area), and collects the exclusion zones of the overlays above it (Global
		 * Airports, custom scenery). Files read ahead are read from there. A tile the project exported itself is passed over:
		 * its edits are in it, and the terrain they are made on is the one below.
		 */
		bool ReadBaseMesh(const int lat, const int lon, const DsfReadOptions &options, const ReadAhead &readAhead, const std::string &project, DsfFile &out,
						  fs::path &file, std::vector<DsfExclusion> &exclusions)
		{
			for (const fs::path &found : FindTileFiles(LibraryManager::GetIndex()->GetPackages(), lat, lon))
			{
				DsfFile dsf;
				std::string error;
				const auto ahead = readAhead.find(found);
				const bool read = ahead != readAhead.end() ? ReadDsf(ahead->second->data(), ahead->second->size(), dsf, options, &error) : LoadDsf(found, dsf, options, &error);
				if (!read)
				{
					SEDX_CORE_WARN_TAG(LOG_TAG, "{}: {}", VFS::ToUtf8(found), error);
					continue;
				}
				if (dsf.IsOverlay())
				{
					for (DsfExclusion &zone : dsf.GetExclusionZones())
						exclusions.push_back(std::move(zone));
					continue;
				}
				if (HasTerrainOfProject(dsf, project))
					continue;
				out = std::move(dsf);
				file = found;
				return true;
			}
			return false;
		}

		/* @brief The .ter behind a terrain definition: a library path (resolved for the tile's region), else relative to the pack. */
		fs::path ResolveTerrain(const std::string &definition, const fs::path &tileFile, const int lat, const int lon)
		{
			if (!fs::path(definition).is_absolute())
			{
				if (fs::path file = LibraryManager::ResolveAt(definition, lat + 0.5, lon + 0.5); !file.empty())
					return file;
			}
			// <pack>/Earth nav data/<folder>/<tile>.dsf -> <pack>
			const fs::path pack = tileFile.parent_path().parent_path().parent_path();
			return VFS::FindCaseInsensitive((pack / definition).lexically_normal()).value_or(fs::path());
		}

		TerrainType LoadTerrainType(const fs::path &file)
		{
			TerrainType type;
			type.file = file;
			std::string error;
			if (file.empty() || !LoadTerrainAsset(file, type.asset, &error))
			{
				if (!file.empty())
					SEDX_CORE_WARN_TAG(LOG_TAG, "{}", error);
				return type;
			}
			type.loaded = true;
			for (const PolygonDecal &decal : type.asset.decals)
				type.decals.emplace_back(decal, file.parent_path());
			if (!type.asset.decalLibrary.empty())
			{
				const fs::path library = LibraryManager::Resolve(type.asset.decalLibrary);
				DecalLibraryAsset decals;
				if (!library.empty() && LoadDecalLibraryAsset(library, decals, &error))
				{
					for (const PolygonDecal &decal : decals.decals)
						type.decals.emplace_back(decal, library.parent_path());
				}
			}
			return type;
		}

		/* @brief A texture of a .ter (relative to baseFolder), decoded on a worker, uploaded once per file and usage. */
		struct TextureRequest
		{
			fs::path file;
			TextureUsage usage = TextureUsage::Albedo;
			DecodedTexture decoded;
		};

		/* @brief Decodes the requests on a few workers (the GPU upload stays on the main thread). */
		void DecodeAll(std::vector<TextureRequest *> &requests)
		{
			RunOnWorkers(requests.size(), [&requests](const size_t i) { requests[i]->decoded = TextureLoader::Decode(requests[i]->file, requests[i]->usage); });
		}

		std::string TextureKey(const fs::path &file, const TextureUsage usage)
		{
			return std::to_string(static_cast<int>(usage)) + "|" + VFS::ToUtf8(file);
		}

		/* @brief Builds the drawn parts' material for a land class: its textures in the xp_terrain.slang slots. */
		Ref<MaterialAsset> MakeTerrainMaterial(State &state, const TerrainType &type, const bool border)
		{
			const TerrainAsset &ter = type.asset;
			const fs::path folder = type.file.parent_path();
			const auto texture = [&state, &folder](const std::string &reference, const TextureUsage usage, const fs::path &base = fs::path()) -> ImageResource *
			{
				if (reference.empty())
					return nullptr;
				const fs::path file = TextureLoader::ResolveTexturePath(base.empty() ? folder : base, reference);
				if (file.empty())
					return nullptr;
				const auto it = state.textures.find(TextureKey(file, usage));
				return it != state.textures.end() ? it->second.Get() : nullptr;
			};

			Ref<MaterialAsset> material = CreateRef<MaterialAsset>();
			material->SetName("Terrain " + type.file.filename().string() + (border ? " (border)" : ""));
			material->SetProperty(MaterialClass::ColorR, 1.0f);
			material->SetProperty(MaterialClass::ColorG, 1.0f);
			material->SetProperty(MaterialClass::ColorB, 1.0f);
			material->SetProperty(MaterialClass::ColorA, 1.0f);
			material->SetProperty(MaterialClass::TextureTilingX, 1.0f);
			material->SetProperty(MaterialClass::TextureTilingY, 1.0f);
			material->SetProperty(MaterialClass::Roughness, 1.0f);
			material->SetProperty(MaterialClass::Metalness, 0.0f);
			material->SetProperty(MaterialClass::Normal, std::max(0.0f, ter.bumpLevel));
			material->SetProperty(MaterialProperty::CullMode, static_cast<float>(CullMode::Back));
			material->SetProperty(MaterialProperty::Terrain, 1.0f);
			material->SetProperty(MaterialProperty::XpMaterial, 1.0f);

			uint32_t flags = border ? FlagBorder : 0u;
			if (border && ter.compositeBorders)
				flags |= FlagCompositeBorder;

			// Base: projected from above, or, on terrain that isn't PROJECTED (orthophotos), mapped by the DSF patch's s / t
			// as X-Plane does (every default .ter is PROJECTED). The projected scales below still size the composite, far
			// and lit textures of such terrain at a kilometer a repeat
			if (ImageResource *base = texture(ter.texture, TextureUsage::Albedo))
				material->SetTexture(MaterialTextureType::Color, base, 0);
			// BASE_TEX_NOWRAP clamps an orthophoto to its own patch; projected terrain keeps repeating, as before
			if (!ter.projected)
				flags |= FlagMeshUv;
			if (!ter.projected && !ter.wrap)
				flags |= FlagClampBase;
			material->SetProperty(MaterialProperty::XpTerrainProjectedS, ter.projected ? ter.projectedS : 1000.0f);
			material->SetProperty(MaterialProperty::XpTerrainProjectedT, ter.projected ? ter.projectedT : 1000.0f);

			// Normal map, gloss and F0 by X-Plane 12's rules (xp_material.slang)
			ImageResource *normal = texture(ter.textureNormal, TextureUsage::Normal);
			if (normal)
			{
				material->SetTexture(MaterialTextureType::Normal, normal, 0);
				material->SetTexture(MaterialTextureType::Normal, TextureLoader::GetNormalCompanion(normal).Get(), NORMAL_COMPANION_SLOT);
			}
			material->SetProperty(MaterialProperty::XpTerrainNormalRatio, ter.normalRatio);
			material->SetProperty(MaterialProperty::XpNormalMode, normal ? (ter.normalMetalness ? 2.0f : 1.0f) : 0.0f);
			material->SetProperty(MaterialProperty::XpSpecularGain, normal ? (ter.specular >= 0.0f ? ter.specular : 1.0f) : 0.0f);
			material->SetProperty(MaterialProperty::XpSuperRoughness, std::max(0.0f, ter.superRoughness));
			material->SetProperty(MaterialProperty::XpDefaultF0, normal ? 0.04f : 0.0f);

			// Composite and its noise
			if (ImageResource *composite = texture(ter.compositeTexture, TextureUsage::Albedo))
			{
				material->SetTexture(MaterialTextureType::Roughness, composite, 0);
				flags |= FlagComposite;
			}
			material->SetProperty(MaterialProperty::XpTerrainCompositeS, ter.compositeProjected ? ter.compositeProjectedS : material->GetProperty(MaterialProperty::XpTerrainProjectedS));
			material->SetProperty(MaterialProperty::XpTerrainCompositeT, ter.compositeProjected ? ter.compositeProjectedT : material->GetProperty(MaterialProperty::XpTerrainProjectedT));
			material->SetProperty(MaterialProperty::XpTerrainCompositeCenter, COMPOSITE_CENTER);
			material->SetProperty(MaterialProperty::XpTerrainCompositeWidth, COMPOSITE_HALF_WIDTH);
			if (ImageResource *noise = texture(ter.compositeNoise, TextureUsage::Data))
			{
				material->SetTexture(MaterialTextureType::Roughness, noise, 3);
				flags |= FlagNoise;
			}

			// Slopes
			if (ImageResource *hill = ter.hill.IsUsed() ? texture(ter.hill.texture, TextureUsage::Albedo) : nullptr)
			{
				material->SetTexture(MaterialTextureType::Roughness, hill, 1);
				material->SetProperty(MaterialProperty::XpTerrainHillStart, ter.hill.angleStart);
				material->SetProperty(MaterialProperty::XpTerrainHillEnd, ter.hill.angleEnd);
				material->SetProperty(MaterialProperty::XpTerrainHillS, ter.hill.projectedS);
				material->SetProperty(MaterialProperty::XpTerrainHillT, ter.hill.projectedT);
				flags |= FlagHill;
			}
			if (ImageResource *cliff = ter.cliff.IsUsed() ? texture(ter.cliff.texture, TextureUsage::Albedo) : nullptr)
			{
				material->SetTexture(MaterialTextureType::Roughness, cliff, 2);
				material->SetProperty(MaterialProperty::XpTerrainCliffStart, ter.cliff.angleStart);
				material->SetProperty(MaterialProperty::XpTerrainCliffEnd, ter.cliff.angleEnd);
				material->SetProperty(MaterialProperty::XpTerrainCliffS, ter.cliff.projectedS);
				material->SetProperty(MaterialProperty::XpTerrainCliffT, ter.cliff.projectedT);
				flags |= FlagCliff;
			}

			// Border mask (overlay patches)
			if (border)
			{
				if (ImageResource *mask = texture(ter.borderTexture, TextureUsage::Data))
					material->SetTexture(MaterialTextureType::Metalness, mask, 0);
				else
					flags &= ~(FlagBorder | FlagCompositeBorder);	// No mask: drawn whole
			}

			// Far texture
			if (ImageResource *farTexture = ter.hasFar ? texture(ter.farTexture, TextureUsage::Albedo) : nullptr)
			{
				const float ratio = std::max(1e-4f, ter.farRatio);
				material->SetTexture(MaterialTextureType::Metalness, farTexture, 1);
				material->SetProperty(MaterialProperty::XpTerrainFarS, material->GetProperty(MaterialProperty::XpTerrainProjectedS) / ratio);
				material->SetProperty(MaterialProperty::XpTerrainFarT, material->GetProperty(MaterialProperty::XpTerrainProjectedT) / ratio);
				material->SetProperty(MaterialProperty::XpTerrainFarStart, ter.farStart);
				material->SetProperty(MaterialProperty::XpTerrainFarEnd, ter.farEnd);
				flags |= FlagFar;
			}

			// Night lighting: LUMINANCE nits (a scenery reference without it); LIT_FADE_PARAMS projects and fades it
			if (ImageResource *lit = texture(ter.textureLit, TextureUsage::Lit))
			{
				material->SetTexture(MaterialTextureType::Emission, lit, 0);
				material->SetProperty(MaterialProperty::EmissiveNits, ter.luminance > 0.0f ? ter.luminance : DEFAULT_LIT_NITS);
				const float litScale = ter.hasLitFade && ter.litFade[0] > 0.0f ? ter.litFade[0] : 0.0f;
				material->SetProperty(MaterialProperty::XpTerrainLitS, litScale > 0.0f ? litScale : material->GetProperty(MaterialProperty::XpTerrainProjectedS));
				material->SetProperty(MaterialProperty::XpTerrainLitT, litScale > 0.0f ? litScale : material->GetProperty(MaterialProperty::XpTerrainProjectedT));
				material->SetProperty(MaterialProperty::XpTerrainLitFadeStart, ter.hasLitFade ? ter.litFade[1] : 0.0f);
				material->SetProperty(MaterialProperty::XpTerrainLitFadeEnd, ter.hasLitFade ? ter.litFade[2] : 0.0f);
				flags |= FlagLit;
			}

			// Tile atlas: the map picks a tile per projected repeat
			if (ter.tiled)
			{
				material->SetProperty(MaterialProperty::XpTilesX, static_cast<float>(ter.tilesX));
				material->SetProperty(MaterialProperty::XpTilesY, static_cast<float>(ter.tilesY));
				ImageResource *map = texture(ter.tileMap, TextureUsage::Data);
				if (map)
					material->SetTexture(MaterialTextureType::Color, map, 1);
				material->SetProperty(MaterialProperty::XpTileMapWidth, map ? static_cast<float>(ter.tilePagesX) : 0.0f);
				material->SetProperty(MaterialProperty::XpTileMapHeight, map ? static_cast<float>(ter.tilePagesY) : 0.0f);
				flags |= FlagTiled;
			}

			// Decals: up to two detail and two normal ones, repeating per meter (the shader works in ground meters)
			int details = 0, normals = 0;
			const float projectedS = material->GetProperty(MaterialProperty::XpTerrainProjectedS);
			for (const auto &[decal, base] : type.decals)
			{
				int &count = decal.normal ? normals : details;
				if (count >= 2)
					continue;
				ImageResource *image = texture(decal.texture, decal.normal ? TextureUsage::Normal : TextureUsage::Decal, base);
				if (!image)
					continue;
				const float perMeterS = decal.scaleS / std::max(0.01f, projectedS);
				const float perMeterT = decal.scaleT / std::max(0.01f, projectedS);
				const int slot = count++;
				if (decal.normal)
				{
					material->SetTexture(MaterialTextureType::Normal, image, 1 + slot);
					material->SetProperty(slot == 0 ? MaterialProperty::XpNormalDecal0Scale : MaterialProperty::XpNormalDecal1Scale, perMeterS);
					material->SetProperty(slot == 0 ? MaterialProperty::XpNormalDecal0Gain : MaterialProperty::XpNormalDecal1Gain, decal.strength * decal.gain);
				}
				else
				{
					material->SetTexture(MaterialTextureType::Color, image, 2 + slot);
					material->SetProperty(slot == 0 ? MaterialProperty::XpDecal0Scale : MaterialProperty::XpDecal1Scale, perMeterS);
					material->SetProperty(slot == 0 ? MaterialProperty::XpDecal0Strength : MaterialProperty::XpDecal1Strength, decal.strength);
					SetDecalKeys(*material, slot, decal.keys);
				}
				if (slot == 0)
					material->SetProperty(decal.normal ? MaterialProperty::XpNormalDecalAspect : MaterialProperty::XpDecalAspect, perMeterT / std::max(1e-6f, perMeterS));
			}
			material->SetProperty(MaterialProperty::XpDrapeMetersU, 1.0f);
			material->SetProperty(MaterialProperty::XpDrapeMetersV, 1.0f);

			material->SetProperty(MaterialProperty::XpTerrainFlags, static_cast<float>(flags));
			return material;
		}

		/* @brief Where X-Plane keeps a tile's water colour map: Resources/bitmaps/world/water/<10 degree block>/<tile>.png. */
		fs::path WaterMapPath(const int lat, const int lon)
		{
			const auto block = [](const int degrees) { return static_cast<int>(std::floor(degrees / 10.0)) * 10; };
			char folder[16], tile[24];
			std::snprintf(folder, sizeof(folder), "%+03d%+04d", block(lat), block(lon));
			std::snprintf(tile, sizeof(tile), "%+03d%+04d.png", lat, lon);
			const fs::path water = LibraryManager::GetInstallPath() / "Resources" / "bitmaps" / "world" / "water";
			if (std::optional<fs::path> found = VFS::FindCaseInsensitive(water / folder / tile))
				return *found;
			return VFS::FindCaseInsensitive(water / "any.png").value_or(fs::path());	// Open water, for tiles without a map
		}

		/* @brief The sea-floor decal X-Plane exports for a tile's region (lib/g10/decals/water.dcl: tropical or the rest of the world). */
		bool FindSeaFloorDecal(const int lat, const int lon, PolygonDecal &decal, fs::path &base)
		{
			const fs::path library = LibraryManager::ResolveAt("lib/g10/decals/water.dcl", lat + 0.5, lon + 0.5);
			DecalLibraryAsset decals;
			std::string error;
			if (library.empty() || !LoadDecalLibraryAsset(library, decals, &error))
				return false;
			for (const PolygonDecal &candidate : decals.decals)
			{
				if (!candidate.normal && !candidate.texture.empty())
				{
					decal = candidate;
					base = library.parent_path();
					return true;
				}
			}
			return false;
		}

		/**
		 * @brief X-Plane's water for a tile's water parts (water.slang, drawn by Renderer::Pass_Water): the tile's water map
		 * over the frame (u east from the tile's west edge, v south from its north edge, a degree each), the sea floor's
		 * decal, the open-water colour where the map is missing.
		 */
		Ref<MaterialAsset> MakeWaterMaterial(const State &state, const int lat, const int lon, ImageResource *map, ImageResource *floorDecal, const float floorStrength)
		{
			Ref<MaterialAsset> material = CreateRef<MaterialAsset>();
			char name[48];
			std::snprintf(name, sizeof(name), "Water %+03d%+04d", lat, lon);
			material->SetName(name);
			material->SetProperty(MaterialProperty::Water, 1.0f);
			material->SetProperty(MaterialClass::ColorR, SrgbToLinear(WATER_SRGB[0]));
			material->SetProperty(MaterialClass::ColorG, SrgbToLinear(WATER_SRGB[1]));
			material->SetProperty(MaterialClass::ColorB, SrgbToLinear(WATER_SRGB[2]));
			material->SetProperty(MaterialClass::ColorA, WATER_CLARITY);
			material->SetProperty(MaterialClass::TextureTilingX, 1.0f);
			material->SetProperty(MaterialClass::TextureTilingY, 1.0f);
			material->SetProperty(MaterialProperty::CullMode, static_cast<float>(CullMode::None));
			if (map)
				material->SetTexture(MaterialTextureType::Color, map, 0);
			const GeoProjection &projection = state.projection;
			material->SetProperty(MaterialProperty::XpWaterMapScaleU, static_cast<float>(1.0 / projection.GetMetersPerDegreeLongitude()));
			material->SetProperty(MaterialProperty::XpWaterMapOffsetU, static_cast<float>(projection.GetDatumLongitude() - lon));
			material->SetProperty(MaterialProperty::XpWaterMapScaleV, static_cast<float>(1.0 / projection.GetMetersPerDegreeLatitude()));
			material->SetProperty(MaterialProperty::XpWaterMapOffsetV, static_cast<float>(lat + 1 - projection.GetDatumLatitude()));
			if (floorDecal)
			{
				material->SetTexture(MaterialTextureType::Color, floorDecal, 1);
				material->SetProperty(MaterialProperty::XpDecal0Scale, 1.0f / std::max(Renderer::GetEnvironmentConstants().water.floorDecalMeters, 0.1f));
				material->SetProperty(MaterialProperty::XpDecal0Strength, std::clamp(floorStrength, 0.0f, 1.0f));
			}
			return material;
		}

		/* @brief Water patches with the water switch off (Phase 10's look): a smooth surface in X-Plane's open water colour. */
		Ref<MaterialAsset> MakeFlatWaterMaterial()
		{
			Ref<MaterialAsset> material = CreateRef<MaterialAsset>();
			material->SetName("Terrain water");
			material->SetProperty(MaterialClass::ColorR, SrgbToLinear(WATER_SRGB[0]));
			material->SetProperty(MaterialClass::ColorG, SrgbToLinear(WATER_SRGB[1]));
			material->SetProperty(MaterialClass::ColorB, SrgbToLinear(WATER_SRGB[2]));
			material->SetProperty(MaterialClass::ColorA, 1.0f);
			material->SetProperty(MaterialClass::TextureTilingX, 1.0f);
			material->SetProperty(MaterialClass::TextureTilingY, 1.0f);
			material->SetProperty(MaterialClass::Roughness, 0.1f);
			material->SetProperty(MaterialClass::Metalness, 0.0f);
			material->SetProperty(MaterialClass::Normal, 0.0f);
			material->SetProperty(MaterialProperty::CullMode, static_cast<float>(CullMode::None));
			material->SetProperty(MaterialProperty::XpMaterial, 1.0f);
			material->SetProperty(MaterialProperty::XpSpecularGain, 0.95f);		// Gloss: calm water
			material->SetProperty(MaterialProperty::XpDefaultF0, 0.02f);
			return material;
		}

		// -------------------------------------------------------
		// The tile's scenery

		/**
		 * @brief Layer heights of the tile's scenery (its drape order; drawn GetDrapeLift of it up): X-Plane's layer order,
		 * all of it above the terrain's border patches (0) and at or below the airport's lowest layers, which draw over it.
		 */
		float SceneryLayerHeight(const std::string_view group, const int offset)
		{
			return 0.001f + 0.0005f * static_cast<float>(GetLayerGroupOrder(group)) + 0.00004f * static_cast<float>(std::clamp(offset, -5, 5));
		}

		bool OnGrounds(const State &state, const Point2 &p)
		{
			return state.groundsMask.Contains(p);
		}

		/** @brief Whether the tile's own scenery is drawn at a place that has terrain. */
		bool InSceneryArea(const State &state, const Point2 &p)
		{
			return !state.sceneryLimited || state.sceneryArea.Overlaps(p, p, p);
		}

		/**
		 * @brief Where the tile's scenery is drawn: everywhere there is terrain, unless the edit areas are too large for it
		 * (SceneTerrain::MAX_SCENERY_SQUARE_MILES); then just around what the terrain was loaded for.
		 */
		TerrainArea GetSceneryArea(State &state, const TerrainArea &wanted)
		{
			constexpr double SQUARE_METERS_PER_SQUARE_MILE = 1609.344 * 1609.344;
			double squareMeters = 0.0;
			for (size_t ring = state.area.rings.size(); ring < wanted.rings.size(); ++ring)
				squareMeters += 0.5 * TwiceAreaOf(wanted.rings[ring]);
			state.sceneryLimited = squareMeters > SceneTerrain::MAX_SCENERY_SQUARE_MILES * SQUARE_METERS_PER_SQUARE_MILE;
			return state.sceneryLimited ? state.area : wanted;
		}

		std::string ExtensionOf(const std::string &path)
		{
			const size_t dot = path.find_last_of('.');
			std::string extension = dot == std::string::npos ? std::string() : path.substr(dot + 1);
			std::ranges::transform(extension, extension.begin(), [](const unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return extension;
		}

		/**
		 * @brief Leaves out of a tile's scenery what X-Plane wouldn't draw: placements with a point in an exclusion zone of
		 * their kind (forests are thinned tree by tree when built), buildings and objects on the airport's grounds or off the
		 * terrain, and what isn't drawn here (anything but forests, facades, beaches, lines, polygons, strings and autogen).
		 */
		void FilterScenery(SceneryTile &tile, const State &state)
		{
			DsfFile &dsf = tile.dsf;
			const auto zoned = [&tile](const std::string_view kind, const double longitude, const double latitude)
			{
				for (const DsfExclusion &zone : tile.exclusions)
				{
					if (zone.kind == kind && zone.Contains(longitude, latitude))
						return true;
				}
				return false;
			};
			const auto onTerrain = [&state](const double longitude, const double latitude)
			{
				const Point2 local = state.projection.ToLocal(latitude, longitude);
				float y = 0.0f;
				return state.surface.HeightAt(local.x, local.z, y) && InSceneryArea(state, local);
			};
			// Areas may lie far apart in a tile: what is between them needn't be planted tree by tree to find that out
			std::vector<Bounds2> areas;
			for (size_t ring = 0; ring < state.sceneryArea.rings.size(); ++ring)
			{
				Bounds2 bounds = GetBounds(state.sceneryArea.rings[ring]);
				const double margin = state.sceneryArea.GetMargin(ring);
				bounds.minX -= margin;
				bounds.minZ -= margin;
				bounds.maxX += margin;
				bounds.maxZ += margin;
				areas.push_back(bounds);
			}
			const auto reachesArea = [&](const DsfPolygonPlacement &polygon)
			{
				Bounds2 bounds;
				for (const DsfPoint &point : polygon.windings[0])
					bounds.Add(state.projection.ToLocal(point.Latitude(), point.Longitude()));
				return std::ranges::any_of(areas, [&bounds](const Bounds2 &area)
				{
					return bounds.maxX >= area.minX && bounds.minX <= area.maxX && bounds.maxZ >= area.minZ && bounds.minZ <= area.maxZ;
				});
			};

			std::erase_if(dsf.polygons, [&](const DsfPolygonPlacement &polygon)
			{
				const std::string extension = polygon.definition < dsf.polygonDefinitions.size() ? ExtensionOf(dsf.polygonDefinitions[polygon.definition]) : std::string();
				const bool autogen = extension == "ags" || extension == "agb";
				if (extension != "for" && extension != "fac" && extension != "bch" && extension != "lin" && extension != "pol" && extension != "str" && !autogen)
				{
					++tile.unsupported;
					return true;
				}
				if (polygon.windings.empty() || polygon.windings[0].empty())
					return false;
				if (!reachesArea(polygon))
					return true;
				if (extension == "for")
					return false;
				const bool building = extension == "fac";
				if (building && !onTerrain(polygon.windings[0][0].Longitude(), polygon.windings[0][0].Latitude()))
					return true;	// Off the terrain: nothing to stand on (not counted as excluded)
				for (const std::vector<DsfPoint> &winding : polygon.windings)
				{
					for (const DsfPoint &point : winding)
					{
						// ASSUMPTION: autogen goes with object and facade zones (its buildings are both); its tiles are kept off
						// the airport's grounds one by one when built
						const bool excluded = autogen ? zoned("obj", point.Longitude(), point.Latitude()) || zoned("fac", point.Longitude(), point.Latitude())
													  : zoned(extension, point.Longitude(), point.Latitude());
						if (excluded || (building && OnGrounds(state, state.projection.ToLocal(point.Latitude(), point.Longitude()))))
						{
							++tile.excluded;
							return true;
						}
					}
				}
				return false;
			});
			std::erase_if(dsf.objects, [&](const DsfObjectPlacement &object)
			{
				if (!onTerrain(object.longitude, object.latitude))
					return true;
				if (zoned("obj", object.longitude, object.latitude) || OnGrounds(state, state.projection.ToLocal(object.latitude, object.longitude)))
				{
					++tile.excluded;
					return true;
				}
				return false;
			});
			std::erase_if(dsf.roads, [&](const DsfRoadSegment &segment)
			{
				for (const DsfRoadPoint &point : segment.points)
				{
					if (zoned("net", point.longitude, point.latitude))
					{
						++tile.excluded;
						return true;
					}
				}
				return false;
			});
			dsf.polygons.shrink_to_fit();
			dsf.objects.shrink_to_fit();
			dsf.roads.shrink_to_fit();
		}

		void ClearScenery(State &state)
		{
			if (state.scenery)
				state.scenery->Clear();
			state.sceneryShown = false;
			state.stats.sceneryPlacements = 0;
			state.stats.sceneryExcluded = 0;
			state.stats.sceneryUnsupported = 0;
			state.stats.sceneryTriangles = 0;
			state.stats.sceneryObjects = 0;
			state.stats.sceneryMilliseconds = 0.0;
		}

		const char *GroupNameOf(const OverlayKind kind)
		{
			switch (kind)
			{
				case OverlayKind::Forest:			return "Forests";
				case OverlayKind::Road:				return "Roads";
				case OverlayKind::Beach:			return "Beaches";
				case OverlayKind::Facade:			return "Buildings";
				case OverlayKind::Line:				return "Lines";
				case OverlayKind::DrapedPolygon:	return "Draped polygons";
				default:							return GetOverlayKindName(kind);
			}
		}

		/* @brief Builds the tiles' scenery onto the terrain: one entity per kind (forests, roads, beaches ...). */
		void BuildScenery(State &state)
		{
			ClearScenery(state);
			state.sceneryShown = true;
			state.sceneryAutogen = SceneTerrain::IsAutogenEnabled();
			state.sceneryTrees3d = Renderer::GetFeatures().trees3d;
			if (state.surface.IsEmpty() || state.sceneryTiles.empty() || state.sceneryArea.rings.empty())
				return;
			const auto start = std::chrono::steady_clock::now();

			OverlayBuilder::Options options;
			options.areaMargin = 0.0;
			for (size_t ring = 0; ring < state.sceneryArea.rings.size(); ++ring)
			{
				for (const Point2 &point : state.sceneryArea.rings[ring])
					options.area.Add(point);
				options.areaMargin = std::max(options.areaMargin, state.sceneryArea.GetMargin(ring));
			}
			options.layerHeight = &SceneryLayerHeight;
			options.drawAutogen = SceneTerrain::IsAutogenEnabled();
			// Autogen tiles, buildings and objects only on the terrain and off the airport's grounds
			options.keepAutogen = [&state](const Point2 &point)
			{
				float y = 0.0f;
				return state.surface.HeightAt(point.x, point.z, y) && !OnGrounds(state, point) && InSceneryArea(state, point);
			};

			std::vector<OverlayBuild> builds;
			builds.reserve(state.sceneryTiles.size());
			double buildMilliseconds = 0.0;
			std::set<std::string> warnings;
			for (const SceneryTile &tile : state.sceneryTiles)
			{
				// Library paths resolve for the tile's region; others are relative to its scenery pack
				const fs::path pack = tile.file.parent_path().parent_path().parent_path();
				const AssetResolver resolver = [lat = tile.lat, lon = tile.lon, pack](const std::string_view path) -> fs::path
				{
					const fs::path relative{ std::string(path) };
					if (!relative.is_absolute())
					{
						if (fs::path file = LibraryManager::ResolveAt(path, lat + 0.5, lon + 0.5); !file.empty())
							return file;
					}
					return VFS::FindCaseInsensitive((pack / relative).lexically_normal()).value_or(fs::path());
				};
				// Trees only on the terrain, outside the airport's grounds and the forest exclusion zones (tree by tree)
				std::vector<const DsfExclusion *> forestZones;
				for (const DsfExclusion &zone : tile.exclusions)
				{
					if (zone.kind == "for")
						forestZones.push_back(&zone);
				}
				options.keepTree = [&state, &forestZones](const Point2 &point)
				{
					float y = 0.0f;
					if (!state.surface.HeightAt(point.x, point.z, y) || OnGrounds(state, point) || !InSceneryArea(state, point))
						return false;
					if (!forestZones.empty())
					{
						double latitude = 0.0, longitude = 0.0;
						state.projection.ToGeo(point, latitude, longitude);
						for (const DsfExclusion *zone : forestZones)
						{
							if (zone->Contains(longitude, latitude))
								return false;
						}
					}
					return true;
				};

				OverlayBuilder builder(resolver, state.projection);
				OverlayBuild &build = builds.emplace_back();
				const auto buildStart = std::chrono::steady_clock::now();
				builder.Build(tile.dsf, options, build);
				buildMilliseconds += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - buildStart).count();
				warnings.insert(build.warnings.begin(), build.warnings.end());
				state.stats.sceneryPlacements += static_cast<uint32_t>(tile.dsf.polygons.size() + tile.dsf.roads.size() + tile.dsf.objects.size());
				state.stats.sceneryExcluded += tile.excluded;
				state.stats.sceneryUnsupported += tile.unsupported;
			}
			options.keepTree = nullptr;

			// One entity per kind
			std::map<std::string, OverlayScene::Group> byName;
			for (const OverlayBuild &build : builds)
			{
				for (const OverlayMesh &mesh : build.meshes)
				{
					OverlayScene::Group &group = byName[GroupNameOf(mesh.kind)];
					group.meshes.push_back(&mesh);
				}
				for (const OverlayObject &object : build.objects)
					byName[object.source == OverlayObject::Source::Autogen ? "Autogen" : "Objects"].objects.push_back(&object);
			}
			std::vector<OverlayScene::Group> groups;
			for (auto &[groupName, group] : byName)
			{
				group.key = groupName;
				group.name = groupName;
				groups.push_back(std::move(group));
			}

			if (!state.scenery)
				state.scenery = std::make_unique<OverlayScene>();
			state.scenery->SetOnTerrain(true, true);
			state.scenery->Build("Terrain scenery " + state.name, groups);
			state.stats.sceneryTriangles = state.scenery->GetStats().triangles;
			state.stats.sceneryMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

			size_t shown = 0;
			for (const std::string &warning : warnings)
			{
				if (shown++ < 10)
					SEDX_CORE_WARN_TAG(LOG_TAG, "Tile scenery: {}", warning);
			}
			state.stats.sceneryObjects = state.scenery->GetStats().objects;
			SEDX_CORE_INFO_TAG(LOG_TAG, "{}: tile scenery: {} placements ({} excluded, {} not drawn), {} entities, {} triangles, {} objects in {:.0f} ms ({:.0f} ms building)", state.name,
				state.stats.sceneryPlacements, state.stats.sceneryExcluded, state.stats.sceneryUnsupported, groups.size(), state.stats.sceneryTriangles, state.stats.sceneryObjects,
				state.stats.sceneryMilliseconds, buildMilliseconds);
		}

		void DestroyRoot(State &state)
		{
			if (entt::registry *registry = GetRegistry(); registry && FindHandle(*registry, state.root) != entt::null)
			{
				if (const Entity root = Scene::TryGetEntityWithUUID(UUID(state.root)))
					Scene::DestroyEntity(root);
				Scene::MarkStructureChanged();
			}
			state.root = 0;
			state.parts.clear();
			state.waterParts.clear();
			state.drawnParts.clear();
			state.mesh.Reset();
			state.materials.clear();
			state.textures.clear();
		}

		/**
		 * @brief Builds the terrain's parts from its tiles, with the height edits or without. Always the same triangles in the same
		 * order: only heights, normals and the depth of the water differ.
		 */
		std::vector<TerrainMeshPart> BuildParts(const State &state, const TerrainHeightStack *heights, std::vector<size_t> &partTiles, TerrainHeightsReport &report)
		{
			std::vector<TerrainMeshPart> parts;
			partTiles.clear();
			report = {};
			double west = 0.0, south = 0.0, east = 0.0, north = 0.0;
			const bool edited = heights && heights->GetBounds(west, south, east, north);
			for (size_t i = 0; i < state.tiles.size(); ++i)
			{
				const DsfFile &tile = state.tiles[i].dsf;
				if (edited && east >= tile.west && west <= tile.east && north >= tile.south && south <= tile.north)
				{
					TerrainShore neighborShore;
					for (size_t other = 0; other < state.tiles.size(); ++other)
					{
						if (other != i)
							neighborShore.insert(neighborShore.end(), state.tiles[other].borderShore.begin(), state.tiles[other].borderShore.end());
					}
					DsfFile changed = tile;
					const TerrainHeightsReport applied = ApplyTerrainHeights(changed, *heights, neighborShore);
					report.corners += applied.corners;
					report.shoreCorners += applied.shoreCorners;
					report.posts += applied.posts;
					BuildTerrainMeshes(changed, state.projection, state.build, parts);
				}
				else
					BuildTerrainMeshes(tile, state.projection, state.build, parts);
				partTiles.resize(parts.size(), i);
			}
			return parts;
		}

		std::vector<float> GetHeights(const TerrainMeshPart &part)
		{
			std::vector<float> heights;
			heights.reserve(part.vertices.size());
			for (const TerrainVertex &vertex : part.vertices)
				heights.push_back(vertex.y);
			return heights;
		}

		/** @brief The drawn vertex of a terrain vertex, lifted over the base for a border patch, with one of its two s / t pairs. */
		Vertex_PosTexNorTan MakeVertex(const TerrainVertex &vertex, const float lift, const bool companion)
		{
			const Vec3 normal(vertex.nx, vertex.ny, vertex.nz);
			const Vec3 tangent = xMath::Normalize(Vec3(1.0f, 0.0f, 0.0f) - normal * vertex.nx);	// East, along the surface
			return Vertex_PosTexNorTan(Vec3(vertex.x, vertex.y + lift, vertex.z), companion ? Vec2(vertex.s2, vertex.t2) : Vec2(vertex.s, vertex.t), normal, tangent);
		}

		/**
		 * @brief Border patches are the lowest drapes (drape order 0): GetDrapeLift(0), 1 cm, over the base, and so under every
		 * other drape (the depth the drape depth pass writes must agree with the drape order).
		 */
		float GetPartLift(const TerrainMeshPart &part)
		{
			return part.overlay ? GetDrapeLift(0.0f) : 0.0f;
		}

		/**
		 * @brief Gives the loaded terrain the heights of the current edits and moves everything that stands on it along.
		 * @return False when the triangles aren't the same ones, so that it has to be loaded again.
		 */
		bool ApplyHeights(State &state)
		{
			const auto start = std::chrono::steady_clock::now();
			TerrainHeightsReport report;
			std::vector<size_t> partTiles;
			std::vector<TerrainMeshPart> parts = BuildParts(state, state.edits.heights.get(), partTiles, report);
			TerrainSurface before = state.surface;
			if (partTiles != state.partTiles || !state.surface.SetHeights(parts))
				return false;

			// Where the ground moved or turned: the triangles around every corner that did
			Bounds2 moved;
			std::vector<uint8_t> changedParts(parts.size(), 0);
			for (size_t p = 0; p < parts.size(); ++p)
			{
				const TerrainMeshPart &was = state.builtParts[p], &is = parts[p];
				if (was.vertices.size() != is.vertices.size() || was.indices != is.indices)
				{
					state.surface = std::move(before);
					return false;
				}
				std::vector<uint8_t> changed(is.vertices.size(), 0);
				for (size_t v = 0; v < is.vertices.size(); ++v)
				{
					const TerrainVertex &a = was.vertices[v], &b = is.vertices[v];
					changed[v] = a.y != b.y || a.nx != b.nx || a.ny != b.ny || a.nz != b.nz;
				}
				for (size_t i = 0; i + 2 < is.indices.size(); i += 3)
				{
					if (!changed[is.indices[i]] && !changed[is.indices[i + 1]] && !changed[is.indices[i + 2]])
						continue;
					changedParts[p] = 1;
					for (size_t k = 0; k < 3; ++k)
						moved.Add(Point2{ is.vertices[is.indices[i + k]].x, is.vertices[is.indices[i + k]].z });
				}
			}
			state.stats.editedCorners = static_cast<uint32_t>(report.corners);
			state.stats.shoreCorners = static_cast<uint32_t>(report.shoreCorners);
			if (!moved.valid)
				return true;

			for (size_t p = 0; p < parts.size(); ++p)
			{
				if (!changedParts[p])
					continue;
				std::vector<float> &unedited = state.uneditedHeights[p];
				if (unedited.empty())
					unedited = GetHeights(state.builtParts[p]);
				if (unedited == GetHeights(parts[p]))
					unedited.clear();
			}
			state.builtParts = std::move(parts);

			std::vector<Vertex_PosTexNorTan> &vertices = state.mesh->GetVertices();
			for (const DrawnPart &drawn : state.drawnParts)
			{
				if (!changedParts[drawn.part] || state.mesh->GetSubMesh(drawn.subMesh).lods.empty())
					continue;
				const TerrainMeshPart &part = state.builtParts[drawn.part];
				const float lift = GetPartLift(part);
				size_t at = state.mesh->GetSubMesh(drawn.subMesh).lods.front().vertex_offset;
				for (const TerrainVertex &vertex : part.vertices)
				{
					vertices[at++] = MakeVertex(vertex, lift, false);
					if (drawn.companions)
						vertices[at++] = MakeVertex(vertex, lift, true);
				}
			}
			state.mesh->CreateGpuBuffers();
			for (const DrawnPart &drawn : state.drawnParts)
			{
				const Entity entity = Scene::TryGetEntityWithUUID(UUID(drawn.entity));
				Entity *stored = entity ? Scene::GetStoredEntity(entity) : nullptr;
				if (Renderable *renderable = stored ? stored->GetComponent<Renderable>() : nullptr)
					renderable->RefreshMesh();
			}

			++state.generation;
			const TerrainShift shift(before, state.surface, moved);
			const double terrainMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			if (state.scenery)
				state.scenery->FollowTerrain(shift);
			for (const auto listener : state.shiftListeners)
				listener(shift);
			SEDX_CORE_INFO_TAG(LOG_TAG, "{}: height edits applied: {} corners differ from the tile, {} at the water's edge kept, in {:.0f} ms ({:.0f} ms the terrain, the rest what stands on it)",
				state.name, report.corners, report.shoreCorners, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), terrainMilliseconds);
			return true;
		}

		/* @brief Gives the water parts X-Plane's water or the flat surface, as the water switch asks. */
		void ShowWater(State &state, const bool water)
		{
			state.waterShown = water;
			entt::registry *registry = GetRegistry();
			if (!registry)
				return;
			for (const State::WaterPart &part : state.waterParts)
			{
				if (FindHandle(*registry, part.entity) == entt::null)
					continue;
				Entity *stored = Scene::GetStoredEntity(Scene::TryGetEntityWithUUID(UUID(part.entity)));
				if (Renderable *renderable = stored ? stored->GetComponent<Renderable>() : nullptr)
					renderable->SetMaterial(water ? part.water : part.flat);
			}
			Scene::MarkStructureChanged();
		}
	}

	// -------------------------------------------------------

	namespace
	{
		/** @brief What the RENDERER panel has the tile's scenery show: any of it, autogen, 3D trees. */
		std::array<bool, 3> GetWantedArt()
		{
			return { SceneTerrain::IsSceneryEnabled(), SceneTerrain::IsAutogenEnabled(), Renderer::GetFeatures().trees3d };
		}

		/** @brief The key the terrain would have, loaded again with the current edits. */
		std::string MakeStateKey(const State &state)
		{
			return MakeAreaKey(state.projection, AddEditAreas(state.area, state.edits.areas, state.projection), state.edits.project);
		}

		/**
		 * @brief Keeps what the terrain couldn't be shown with, which decides what is worth another try.
		 * @param broke It ended in an error; otherwise there is nothing to show.
		 */
		void SetFailed(State &state, const bool broke)
		{
			state.failedKey = MakeStateKey(state);
			state.failedBroke = broke;
			state.failedArt = GetWantedArt();
		}

		/**
		 * @brief Loads the terrain again for the same place. What stands on it moves along with the ground, unless that comes from
		 * other files now, or something stands where there was no terrain before (or is none any more): GetSourceGeneration() says
		 * so to those who have to build it again then.
		 */
		void LoadAgain(State &state)
		{
			const TerrainSurface before = state.surface;
			const double datumElevation = state.datumElevation;
			std::map<std::pair<int, int>, fs::path> files;
			for (const TerrainTile &tile : state.tiles)
				files[{ tile.lat, tile.lon }] = tile.file;

			const GeoProjection projection = state.projection;
			const TerrainArea area = state.area;
			const std::string name = state.name;
			const std::vector<std::vector<Point2>> grounds = state.grounds;
			if (!SceneTerrain::Load(projection, area, name, state.fallbackElevation, grounds))
			{
				// The ground is gone, and nothing is left to move along with: building again what stood on it tries the load once more
				// (and with other edits, or Reload(), again)
				++state.sourceGeneration;
				return;
			}
			const bool otherFiles = std::ranges::any_of(state.tiles, [&files](const TerrainTile &tile)
			{
				const auto file = files.find({ tile.lat, tile.lon });
				return file != files.end() && file->second != tile.file;
			});
			if (otherFiles || state.datumElevation != datumElevation)
			{
				++state.sourceGeneration;
				return;
			}
			// The tile's own scenery was built on the new ground just now
			Bounds2 both = before.GetBounds();
			both.Add(state.surface.GetBounds());
			const TerrainShift shift(before, state.surface, both);
			for (const auto listener : state.shiftListeners)
				listener(shift);
			if (shift.HasOtherCover())
				++state.sourceGeneration;
		}

		/**
		 * @brief Changes the loaded terrain. An error on the way (out of memory, most likely) would end the editor if it were
		 * passed on, and leaves the ground changed in parts: the terrain goes then, and GetSourceGeneration() has whoever has
		 * something standing on it build that again, which loads the terrain from the start.
		 */
		template <typename Change>
		void TryToChange(State &state, const Change &change)
		{
			try
			{
				change();
				return;
			}
			catch (const std::exception &e)
			{
				SEDX_CORE_ERROR_TAG(LOG_TAG, "{}: the terrain can't be changed, loading it from the start: {}", state.name, e.what());
			}
			SceneTerrain::Unload();
			SetFailed(state, true);
			++state.sourceGeneration;
		}
	}

	bool SceneTerrain::Load(const GeoProjection &projection, const TerrainArea &area, const std::string &name, const double fallbackElevation,
							const std::vector<std::vector<Point2>> &grounds)
	{
		State &state = GetState();
		bool broke = false;
		try
		{
			if (LoadTiles(projection, area, name, fallbackElevation, grounds, broke))
				return true;
		}
		catch (const std::exception &e)
		{
			broke = true;
			// Out of memory, most likely. Passed on, it would end the editor: the scene goes without terrain instead
			SEDX_CORE_ERROR_TAG(LOG_TAG, "{}: the terrain can't be shown: {}", name, e.what());
		}
		const bool wanted = !state.areaKey.empty();		// Not switched off, and there was somewhere to show it
		Unload();										// Nothing may stand on what was built of it
		if (wanted)
			SetFailed(state, broke);
		return false;
	}

	bool SceneTerrain::LoadTiles(const GeoProjection &projection, const TerrainArea &area, const std::string &name, const double fallbackElevation,
								 const std::vector<std::vector<Point2>> &grounds, bool &broke)
	{
		State &state = GetState();
		const ReadAhead readAhead = std::exchange(state.readAhead, {});	// Dropped once this load is done
		if (!IsEnabled())
		{
			Unload();
			return false;
		}
		const TerrainArea wanted = AddEditAreas(area, state.edits.areas, projection);
		if (wanted.rings.empty())
		{
			Unload();
			return false;
		}
		const uint8_t season = LibraryManager::GetSeason();
		const std::string areaKey = MakeAreaKey(projection, wanted, state.edits.project);
		if (state.root != 0 && state.areaKey == areaKey)
		{
			if (entt::registry *registry = GetRegistry(); registry && FindHandle(*registry, state.root) != entt::null)
				return true;
		}
		Unload();
		state.areaKey = areaKey;
		state.projection = projection;
		state.season = season;
		state.fallbackElevation = fallbackElevation;
		state.name = name;
		state.area = area;
		state.grounds = grounds;

		const auto start = std::chrono::steady_clock::now();
		entt::registry *registry = GetRegistry();
		if (!registry || LibraryManager::GetIndex()->GetPackages().empty())
			return false;

		// The tiles under the area, read with their terrain, rasters and own scenery (overlay packs: just their exclusions)
		DsfReadOptions options;
		options.overlays = true;
		options.overlaysOnlyInBaseMesh = true;
		options.terrain = true;
		options.rasters = true;
		options.rasterNames = { "elevation", "sea_level", "spr1", "spr2", "sum1", "sum2", "fal1", "fal2", "win1", "win2" };

		struct Tile
		{
			int lat = 0, lon = 0;
			DsfFile dsf;
			fs::path file;
			std::vector<DsfExclusion> exclusions;
		};
		std::atomic<bool> readBroke{ false };
		std::vector<std::future<std::unique_ptr<Tile>>> reads;
		for (const TerrainTileBox &box : wanted.GetTiles(projection))
		{
			options.areaWest = box.west;
			options.areaSouth = box.south;
			options.areaEast = box.east;
			options.areaNorth = box.north;
			// What the reads share stays as it is until the last of them is done, which is waited for below
			reads.push_back(std::async(std::launch::async, [lat = box.latitude, lon = box.longitude, options, &readAhead, &project = state.edits.project, &readBroke]() -> std::unique_ptr<Tile>
			{
				try
				{
					auto tile = std::make_unique<Tile>();
					tile->lat = lat;
					tile->lon = lon;
					return ReadBaseMesh(lat, lon, options, readAhead, project, tile->dsf, tile->file, tile->exclusions) ? std::move(tile) : nullptr;
				}
				catch (const std::exception &e)
				{
					// Out of memory, most likely. Passed on, it would end the editor: the area goes without this tile instead
					SEDX_CORE_ERROR_TAG(LOG_TAG, "Tile {} can't be read: {}", GetDsfTileName(lat, lon), e.what());
					readBroke = true;
					return nullptr;
				}
			}));
		}
		std::vector<std::unique_ptr<Tile>> tiles;
		for (auto &read : reads)
		{
			if (std::unique_ptr<Tile> tile = read.get())
				tiles.push_back(std::move(tile));
		}
		broke = readBroke;
		if (tiles.empty())
		{
			if (!broke)
				SEDX_CORE_WARN_TAG(LOG_TAG, "{}: no base mesh found for the tiles around it (Global Scenery not installed?)", name);
			return false;
		}
		const double readMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

		// y = 0 at the terrain's height under the frame's datum, as the tile has it: height edits must not move everything else
		state.datumElevation = fallbackElevation;
		const double datumLat = projection.GetDatumLatitude(), datumLon = projection.GetDatumLongitude();
		for (const std::unique_ptr<Tile> &tile : tiles)
		{
			const DsfRaster *elevation = tile->dsf.FindRaster("elevation");
			if (elevation && datumLat >= tile->dsf.south && datumLat <= tile->dsf.north && datumLon >= tile->dsf.west && datumLon <= tile->dsf.east)
				state.datumElevation = elevation->Sample(datumLon, datumLat, tile->dsf.west, tile->dsf.south, tile->dsf.east, tile->dsf.north);
		}

		state.build = {};
		state.build.datumElevation = state.datumElevation;
		state.build.area = wanted;
		state.build.waterCellSize = Renderer::GetEnvironmentConstants().water.gridCellM;	// Room for water.slang's tessellation

		// The tiles as they are in the file, for the height edits; the rest of each stays with its scenery (below)
		state.tiles.clear();
		for (const std::unique_ptr<Tile> &tile : tiles)
		{
			TerrainTile &kept = state.tiles.emplace_back();
			kept.lat = tile->lat;
			kept.lon = tile->lon;
			kept.file = tile->file;
			kept.dsf.west = tile->dsf.west;
			kept.dsf.south = tile->dsf.south;
			kept.dsf.east = tile->dsf.east;
			kept.dsf.north = tile->dsf.north;
			kept.dsf.terrainDefinitions = tile->dsf.terrainDefinitions;
			kept.dsf.terrainPatches = std::move(tile->dsf.terrainPatches);
			for (DsfRaster &raster : tile->dsf.rasters)
			{
				if (raster.name == "elevation" || raster.name == "sea_level")
					kept.dsf.rasters.push_back(std::move(raster));
			}
			tile->dsf.terrainPatches = {};
			tile->dsf.rasters = {};
			AddTerrainBorderShore(kept.dsf, kept.borderShore);
		}

		TerrainHeightsReport heightsReport;
		state.builtParts = BuildParts(state, nullptr, state.partTiles, heightsReport);
		state.uneditedHeights.assign(state.builtParts.size(), {});
		if (state.edits.heights && !state.edits.heights->IsEmpty())
		{
			std::vector<TerrainMeshPart> edited = BuildParts(state, state.edits.heights.get(), state.partTiles, heightsReport);
			for (size_t p = 0; p < edited.size() && p < state.builtParts.size(); ++p)
			{
				if (std::vector<float> heights = GetHeights(state.builtParts[p]); heights != GetHeights(edited[p]))
					state.uneditedHeights[p] = std::move(heights);
			}
			state.builtParts = std::move(edited);
		}
		state.surface.Build(state.builtParts);
		const auto tileOf = [&](const size_t part) -> const Tile * { return tiles[state.partTiles[part]].get(); };

		// Land classes: their .ter (resolved for the tile's library region) and every texture they use, decoded on workers
		std::map<std::string, TerrainType> types;	// By resolved file
		std::map<std::pair<const Tile *, std::string>, std::string> typeOf;
		std::map<std::string, TextureRequest> requests;
		const auto request = [&requests](const fs::path &folder, const std::string &reference, const TextureUsage usage)
		{
			if (reference.empty())
				return;
			const fs::path file = TextureLoader::ResolveTexturePath(folder, reference);
			if (file.empty())
				return;
			const std::string key = TextureKey(file, usage);
			if (requests.contains(key))
				return;
			TextureRequest &entry = requests[key];
			entry.file = file;
			entry.usage = usage;
		};
		// Water: each tile's water map and its region's sea-floor decal
		struct TileWater
		{
			fs::path map;
			fs::path floorDecal;
			float floorStrength = 1.0f;
		};
		std::map<const Tile *, TileWater> tileWater;
		for (size_t p = 0; p < state.builtParts.size(); ++p)
		{
			const Tile *tile = tileOf(p);
			if (!state.builtParts[p].water || state.builtParts[p].indices.empty() || tileWater.contains(tile))
				continue;
			TileWater &water = tileWater[tile];
			water.map = WaterMapPath(tile->lat, tile->lon);
			if (!water.map.empty())
				request(water.map.parent_path(), water.map.filename().string(), TextureUsage::DataAlbedo);
			PolygonDecal decal;
			fs::path base;
			if (FindSeaFloorDecal(tile->lat, tile->lon, decal, base))
			{
				water.floorDecal = TextureLoader::ResolveTexturePath(base, decal.texture);
				water.floorStrength = decal.strength;
				request(base, decal.texture, TextureUsage::Data);
			}
		}

		uint32_t missing = 0;
		for (size_t p = 0; p < state.builtParts.size(); ++p)
		{
			const TerrainMeshPart &part = state.builtParts[p];
			const Tile *tile = tileOf(p);
			if (part.water || typeOf.contains({ tile, part.definition }))
				continue;
			const fs::path file = ResolveTerrain(part.definition, tile->file, tile->lat, tile->lon);
			const std::string key = VFS::ToUtf8(file);
			typeOf[{ tile, part.definition }] = key;
			if (types.contains(key))
				continue;
			TerrainType type = LoadTerrainType(file);
			if (!type.loaded)
			{
				++missing;
				SEDX_CORE_WARN_TAG(LOG_TAG, "Terrain type not found or unreadable: {}", part.definition);
			}
			else
			{
				const TerrainAsset &ter = type.asset;
				const fs::path folder = file.parent_path();
				request(folder, ter.texture, TextureUsage::Albedo);
				request(folder, ter.textureNormal, TextureUsage::Normal);
				request(folder, ter.compositeTexture, TextureUsage::Albedo);
				request(folder, ter.compositeNoise, TextureUsage::Data);
				request(folder, ter.borderTexture, TextureUsage::Data);
				request(folder, ter.hill.texture, TextureUsage::Albedo);
				request(folder, ter.cliff.texture, TextureUsage::Albedo);
				request(folder, ter.farTexture, TextureUsage::Albedo);
				request(folder, ter.textureLit, TextureUsage::Lit);
				request(folder, ter.tileMap, TextureUsage::Data);
				int details = 0, normals = 0;
				for (const auto &[decal, base] : type.decals)
				{
					int &count = decal.normal ? normals : details;
					if (count++ < 2)
						request(base, decal.texture, decal.normal ? TextureUsage::Normal : TextureUsage::Decal);
				}
			}
			types.emplace(key, std::move(type));
		}
		std::vector<TextureRequest *> pending;
		for (auto &[key, entry] : requests)
			pending.push_back(&entry);
		DecodeAll(pending);
		for (auto &[key, entry] : requests)
		{
			TextureInfo info;
			if (Ref<ImageResource> image = TextureLoader::Upload(entry.decoded, &info))
				state.textures.emplace(key, std::move(image));
			else
				SEDX_CORE_WARN_TAG(LOG_TAG, "Terrain texture not found or unreadable: {}{}", VFS::ToUtf8(entry.file), info.error.empty() ? std::string() : " (" + info.error + ")");
		}

		// One mesh, a sub-mesh per part; the root at the scene's origin (the airport's frame)
		const Entity root = Scene::CreateEntity(name.empty() ? std::string("Terrain") : "Terrain " + name);
		const entt::entity rootHandle = static_cast<entt::entity>(root);
		if (!registry->valid(rootHandle))
			return false;
		state.root = GetId(*registry, rootHandle);
		state.mesh = CreateRef<Mesh>();
		state.mesh->SetFlags(0);
		state.mesh->SetResourceName("Terrain " + name);

		struct Drawn
		{
			std::string name;
			Ref<MaterialAsset> material;
			Ref<MaterialAsset> flatWater;	// Water: the material with the water switch off
			bool border = false;
			bool water = false;
			bool companions = false;
			uint32_t order = 0;
			uint32_t subMesh = 0;
			size_t part = 0;
		};
		const auto loadedTexture = [&state](const fs::path &file, const TextureUsage usage) -> ImageResource *
		{
			const auto it = file.empty() ? state.textures.end() : state.textures.find(TextureKey(file, usage));
			return it != state.textures.end() ? it->second.Get() : nullptr;
		};
		std::vector<Drawn> drawn;
		uint32_t triangles = 0;
		for (size_t p = 0; p < state.builtParts.size(); ++p)
		{
			const TerrainMeshPart &part = state.builtParts[p];
			const Tile *tile = tileOf(p);
			if (part.indices.empty())
				continue;
			Drawn item;
			bool borderCompanions = false;
			item.border = part.overlay;
			item.water = part.water;
			item.order = part.order;
			if (part.water)
			{
				auto flat = state.materials.find("water");
				if (flat == state.materials.end())
					flat = state.materials.emplace("water", MakeFlatWaterMaterial()).first;
				const std::string key = "water|" + std::to_string(tile->lat) + "," + std::to_string(tile->lon);
				auto it = state.materials.find(key);
				if (it == state.materials.end())
				{
					const TileWater &water = tileWater[tile];
					it = state.materials.emplace(key, MakeWaterMaterial(state, tile->lat, tile->lon, loadedTexture(water.map, TextureUsage::DataAlbedo),
						loadedTexture(water.floorDecal, TextureUsage::Data), water.floorStrength)).first;
				}
				item.material = it->second;
				item.flatWater = flat->second;
				item.name = "Water";
			}
			else
			{
				const std::string &typeKey = typeOf[{ tile, part.definition }];
				const TerrainType &type = types[typeKey];
				if (!type.loaded)
					continue;
				const std::string key = typeKey + (part.overlay ? "|border" : "");
				auto it = state.materials.find(key);
				if (it == state.materials.end())
					it = state.materials.emplace(key, MakeTerrainMaterial(state, type, part.overlay)).first;
				item.material = it->second;
				item.name = type.file.stem().string() + (part.overlay ? " (border)" : "");
				borderCompanions = BorderUvFollows(*item.material);
			}

			// An overlay of terrain that isn't PROJECTED has two s / t pairs, its base texture's and its border mask's,
			// and a vertex holds one: each vertex is followed by a companion (the same vertex with the border s / t)
			// that no triangle uses, which the g-buffer's vertex stage reads (xp_terrain_border_uv_follows)
			// at vertex_id + SV_StartVertexLocation + 1 in the global geometry buffer, in every draw path. The pairs stay
			// in order: the mesh has no flags (no optimizing) and AddGeometry makes no LODs
			std::vector<Vertex_PosTexNorTan> vertices;
			vertices.reserve(part.vertices.size() * (borderCompanions ? 2 : 1));
			const float lift = GetPartLift(part);
			for (const TerrainVertex &vertex : part.vertices)
			{
				vertices.push_back(MakeVertex(vertex, lift, false));
				if (borderCompanions)
					vertices.push_back(MakeVertex(vertex, lift, true));
			}
			std::vector<uint32_t> indices = part.indices;
			if (borderCompanions)
			{
				for (uint32_t &index : indices)
					index *= 2;
			}
			state.mesh->AddGeometry(vertices, indices, false, &item.subMesh);
			triangles += static_cast<uint32_t>(indices.size() / 3);
			item.part = p;
			item.companions = borderCompanions;
			drawn.push_back(std::move(item));
		}
		if (drawn.empty())
			return false;
		state.mesh->CreateGpuBuffers();

		for (const Drawn &item : drawn)
		{
			const Entity entity = Scene::CreateEntity(item.name);
			const entt::entity handle = static_cast<entt::entity>(entity);
			if (!registry->valid(handle))
				continue;
			Attach(*registry, handle, rootHandle);
			state.parts.push_back(GetId(*registry, handle));
			Entity *stored = Scene::GetStoredEntity(entity);
			Renderable *renderable = stored ? stored->AddComponent<Renderable>() : nullptr;
			if (!renderable)
				continue;
			renderable->SetMesh(state.mesh.Get(), item.subMesh);
			state.drawnParts.push_back({ item.part, item.subMesh, GetId(*registry, handle), item.companions });
			if (item.water)
			{
				state.waterParts.push_back({ GetId(*registry, handle), item.material, item.flatWater });
				renderable->SetMaterial(Renderer::GetFeatures().water ? item.material : item.flatWater);
			}
			else
			{
				renderable->SetMaterial(item.material);
			}
			renderable->SetFlag(CastsShadows, !item.border && !item.water);
			// Border patches draw over the base in the DSF's order, below everything an airport drapes
			if (item.border)
				renderable->SetDrapeOrder(Renderable::MakeDrapeOrder(0.0f, item.order));
		}

		state.waterShown = Renderer::GetFeatures().water;

		state.stats = {};
		state.stats.tiles = static_cast<uint32_t>(tiles.size());
		state.stats.triangles = triangles;
		state.stats.parts = static_cast<uint32_t>(drawn.size());
		state.stats.terrainTypes = static_cast<uint32_t>(std::count_if(types.begin(), types.end(), [](const auto &entry) { return entry.second.loaded; }));
		state.stats.missingTypes = missing;
		state.stats.textures = static_cast<uint32_t>(state.textures.size());
		state.stats.datumElevation = state.datumElevation;
		state.stats.editedCorners = static_cast<uint32_t>(heightsReport.corners);
		state.stats.shoreCorners = static_cast<uint32_t>(heightsReport.shoreCorners);
		state.stats.loadMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		std::string files;
		for (const std::unique_ptr<Tile> &tile : tiles)
			files += (files.empty() ? "" : ", ") + tile->file.filename().string() + " (" + tile->file.parent_path().parent_path().parent_path().filename().string() + ")";
		SEDX_CORE_INFO_TAG(LOG_TAG, "{}: {} triangles in {} parts from {} ({} land classes, {} missing; {} textures; {} art), y = 0 at {:.1f} m MSL, in {:.0f} ms ({:.0f} ms reading, {} file{} read ahead)",
			name, triangles, drawn.size(), files, state.stats.terrainTypes, missing, state.stats.textures, SeasonArtName(season), state.datumElevation, state.stats.loadMilliseconds,
			readMilliseconds, readAhead.size(), readAhead.size() == 1 ? "" : "s");

		// The tiles' own scenery, kept filtered so its switch can show it again without reading the tiles
		state.groundsMask.Build(grounds);
		state.sceneryArea = GetSceneryArea(state, wanted);
		if (state.sceneryLimited)
			SEDX_CORE_INFO_TAG(LOG_TAG, "{}: the edit areas are larger than {:.0f} square miles together, so they are shown without the tile's scenery", name, MAX_SCENERY_SQUARE_MILES);
		for (std::unique_ptr<Tile> &tile : tiles)
		{
			SceneryTile &scenery = state.sceneryTiles.emplace_back();
			scenery.lat = tile->lat;
			scenery.lon = tile->lon;
			scenery.file = tile->file;
			scenery.dsf = std::move(tile->dsf);
			scenery.exclusions = std::move(tile->exclusions);
			FilterScenery(scenery, state);
		}
		if (IsSceneryEnabled())
			BuildScenery(state);
		++state.generation;
		Renderer::SetGroundShown(true);
		return true;
	}

	bool SceneTerrain::ReadSeasonRasters(const double latitude, const double longitude, std::array<float, 8> &days)
	{
		State &state = GetState();
		state.readAhead.clear();
		if (!LibraryManager::GetIndex())
			return false;

		DsfReadOptions options;
		options.overlays = false;
		options.rasters = true;
		options.rasterNames.assign(Environment::DSF_SEASON_RASTERS.begin(), Environment::DSF_SEASON_RASTERS.end());
		const int lat = static_cast<int>(std::floor(latitude)), lon = static_cast<int>(std::floor(longitude));
		for (const fs::path &file : FindTileFiles(LibraryManager::GetIndex()->GetPackages(), lat, lon))
		{
			// Unpacked once: the rasters come from these bytes, and so does the terrain the next Load() builds
			std::string bytes, error;
			if (!VFS::ReadFile(file, bytes, &error))
			{
				SEDX_CORE_WARN_TAG(LOG_TAG, "{}: {}", VFS::ToUtf8(file), error);
				continue;
			}
			auto unpacked = std::make_shared<std::vector<uint8_t>>();
			const uint8_t *data = reinterpret_cast<const uint8_t *>(bytes.data());
			if (!Is7zArchive(data, bytes.size()))
				unpacked->assign(data, data + bytes.size());
			else if (!Extract7zFirstFile(data, bytes.size(), *unpacked, &error))
			{
				SEDX_CORE_WARN_TAG(LOG_TAG, "{}: the compressed DSF can't be unpacked: {}", VFS::ToUtf8(file), error);
				continue;
			}
			bytes = {};
			DsfFile dsf;
			if (!ReadDsf(unpacked->data(), unpacked->size(), dsf, options, &error))
			{
				SEDX_CORE_WARN_TAG(LOG_TAG, "{}: {}", VFS::ToUtf8(file), error);
				continue;
			}
			if (IsEnabled())
				state.readAhead.emplace(file, std::move(unpacked));
			if (dsf.IsOverlay())
				continue;

			// The base mesh: its rasters at the place
			for (size_t i = 0; i < days.size(); ++i)
			{
				const DsfRaster *raster = dsf.FindRaster(Environment::DSF_SEASON_RASTERS[i]);
				if (!raster)
					return false;
				days[i] = raster->SampleNearest(longitude, latitude, dsf.west, dsf.south, dsf.east, dsf.north);
			}
			return true;
		}
		return false;
	}

	void SceneTerrain::ApplyPlaceSeasons(const std::string &name, const double elevationMeters, const GeoProjection &projection)
	{
		const double latitude = projection.GetDatumLatitude(), longitude = projection.GetDatumLongitude();
		Environment::World &world = Environment::Get();
		world.SetAirportLocation(latitude, longitude, static_cast<float>(elevationMeters));	// The editor does it next frame: too late
		std::array<float, 8> days{};
		const auto start = std::chrono::steady_clock::now();
		bool read = false;
		try
		{
			read = ReadSeasonRasters(latitude, longitude, days);
		}
		catch (const std::exception &e)
		{
			// Out of memory, most likely: the seasons come from the dates then, and Load() sees whether the terrain fits
			SEDX_CORE_ERROR_TAG(LOG_TAG, "{}: the season rasters can't be read: {}", name, e.what());
			GetState().readAhead.clear();
		}
		const double milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		world.SetSeasonRanges(read ? Environment::MakeDsfSeasonRanges(days) : std::nullopt, latitude, longitude);
		const Environment::EnvironmentDerived &derived = world.GetDerived();
		LibraryManager::SetSeason(derived.scenerySeason.bits);

		const char *source = derived.seasonFromDsf ? "the DSF's season rasters" : "the fixed dates by latitude";
		if (read)
			SEDX_CORE_INFO_TAG(LOG_TAG, "{}: {} on day {} from {} (spring {:.0f}-{:.0f}, summer {:.0f}-{:.0f}, fall {:.0f}-{:.0f}, winter {:.0f}-{:.0f}; read in {:.0f} ms); scenery art: {}",
				name, Environment::GetSeasonName(derived.season.season), derived.dayOfYear, source, days[0], days[1], days[2], days[3], days[4], days[5], days[6],
				days[7], milliseconds, Environment::GetSeasonName(derived.scenerySeason.season));
		else
			SEDX_CORE_INFO_TAG(LOG_TAG, "{}: {} on day {} from {} (no season rasters); scenery art: {}", name, Environment::GetSeasonName(derived.season.season),
				derived.dayOfYear, source, Environment::GetSeasonName(derived.scenerySeason.season));
	}

	void SceneTerrain::SetEdits(TerrainEdits edits)
	{
		State &state = GetState();
		const auto isNothing = [](const std::shared_ptr<const TerrainHeightStack> &heights) { return !heights || heights->IsEmpty(); };
		const bool sameHeights = state.edits.heights == edits.heights || (isNothing(state.edits.heights) && isNothing(edits.heights));
		state.edits = std::move(edits);
		if (!IsLoaded())
		{
			// Whoever has something standing here tries again: for other areas there may be terrain, and what ended in an error
			// may fit into memory with other heights. Where there is no terrain, other heights don't bring any
			if (IsEnabled() && HasFailed() && (state.failedKey != MakeStateKey(state) || (state.failedBroke && !sameHeights)))
				++state.sourceGeneration;
			return;
		}
		TryToChange(state, [&state, sameHeights]
		{
			if (state.areaKey != MakeStateKey(state))
				LoadAgain(state);
			else if (!sameHeights && !ApplyHeights(state))
			{
				SEDX_CORE_WARN_TAG(LOG_TAG, "{}: the terrain has other triangles with the height edits, loading it again", state.name);
				state.areaKey.clear();
				LoadAgain(state);
			}
		});
	}

	void SceneTerrain::Reload()
	{
		State &state = GetState();
		if (!IsLoaded() && !HasFailed())
			return;
		if (IsLoaded())
		{
			TryToChange(state, [&state]
			{
				state.areaKey.clear();
				LoadAgain(state);
			});
		}
		++state.sourceGeneration;			// The files may have changed: other triangles, not only other heights
	}

	const TerrainEdits &SceneTerrain::GetEdits()
	{
		return GetState().edits;
	}

	void SceneTerrain::AddShiftListener(void (*listener)(const TerrainShift &shift))
	{
		GetState().shiftListeners.push_back(listener);
	}

	std::vector<SceneTerrain::TileInfo> SceneTerrain::GetTiles()
	{
		std::vector<TileInfo> tiles;
		for (const TerrainTile &tile : GetState().tiles)
			tiles.push_back({ tile.lat, tile.lon, tile.file });
		return tiles;
	}

	const std::vector<TerrainMeshPart> &SceneTerrain::GetParts()
	{
		return GetState().builtParts;
	}

	size_t SceneTerrain::GetPartTile(const size_t part)
	{
		const State &state = GetState();
		return part < state.partTiles.size() ? state.partTiles[part] : 0;
	}

	const std::vector<float> &SceneTerrain::GetUneditedHeights(const size_t part)
	{
		static const std::vector<float> SAME;
		const State &state = GetState();
		return part < state.uneditedHeights.size() ? state.uneditedHeights[part] : SAME;
	}

	bool SceneTerrain::IsSceneryLimited()
	{
		return GetState().sceneryLimited;
	}

	void SceneTerrain::Unload()
	{
		State &state = GetState();
		state.readAhead.clear();
		if (state.root != 0 || !state.surface.IsEmpty())
			++state.generation;
		ClearScenery(state);
		state.sceneryTiles.clear();
		state.grounds.clear();
		state.groundsMask = GroundsMask();
		DestroyRoot(state);
		Renderer::SetGroundShown(false);
		state.surface.Clear();
		state.tiles.clear();
		state.builtParts.clear();
		state.partTiles.clear();
		state.uneditedHeights.clear();
		state.sceneryArea = {};
		state.sceneryLimited = false;
		state.areaKey.clear();
		state.failedKey.clear();
		state.failedBroke = false;
		state.stats = {};
	}

	bool SceneTerrain::IsLoaded()
	{
		return GetState().root != 0 && !GetState().surface.IsEmpty();
	}

	bool SceneTerrain::HasFailed()
	{
		return !GetState().failedKey.empty();
	}

	const TerrainSurface &SceneTerrain::GetSurface()
	{
		return GetState().surface;
	}

	float SceneTerrain::GetHeight(const double x, const double z)
	{
		return GetState().surface.HeightOr(x, z, 0.0f);
	}

	double SceneTerrain::GetDatumElevation()
	{
		return GetState().datumElevation;
	}

	float SceneTerrain::ElevationToY(const double elevationMsl, const double x, const double z)
	{
		return static_cast<float>(elevationMsl - GetState().datumElevation - GetTerrainCurvatureDrop(x, z));
	}

	uint64_t SceneTerrain::GetRootId()
	{
		return GetState().root;
	}

	uint64_t SceneTerrain::GetSourceGeneration()
	{
		return GetState().sourceGeneration;
	}

	uint64_t SceneTerrain::GetGeneration()
	{
		return GetState().generation;
	}

	bool SceneTerrain::IsInFrame(const GeoProjection &projection)
	{
		const State &state = GetState();
		return IsLoaded() && std::abs(projection.GetDatumLatitude() - state.projection.GetDatumLatitude()) < 1e-7 &&
			   std::abs(projection.GetDatumLongitude() - state.projection.GetDatumLongitude()) < 1e-7;
	}

	bool SceneTerrain::Contains(const uint64_t entityId)
	{
		const State &state = GetState();
		entt::registry *registry = GetRegistry();
		if (!registry || state.root == 0)
			return false;
		if (state.scenery && state.scenery->Contains(entityId))
			return true;
		uint64_t id = entityId;
		for (int depth = 0; id != 0 && depth < MAX_DEPTH; ++depth)
		{
			if (id == state.root)
				return true;
			const entt::entity handle = FindHandle(*registry, id);
			if (handle == entt::null)
				return false;
			const RelationshipComponent *relationship = registry->try_get<RelationshipComponent>(handle);
			id = relationship ? static_cast<uint64_t>(relationship->pParentHandle) : 0;
		}
		return false;
	}

	SceneTerrain::Stats SceneTerrain::GetStats()
	{
		return GetState().stats;
	}

	void SceneTerrain::SetEnabled(const bool enabled)
	{
		RendererFeatures features = Renderer::GetFeatures();
		features.terrain = enabled;
		Renderer::SetFeatures(features);
		if (!enabled)
			Unload();
	}

	bool SceneTerrain::IsEnabled()
	{
		return Renderer::GetFeatures().terrain;
	}

	bool SceneTerrain::IsSceneryEnabled()
	{
		return Renderer::GetFeatures().terrainScenery;
	}

	bool SceneTerrain::IsAutogenEnabled()
	{
		return Renderer::GetFeatures().autogen;
	}

	void SceneTerrain::Update()
	{
		State &state = GetState();
		// What ended in an error may fit into memory with less scenery, so whoever has something standing here tries again
		if (state.failedBroke && IsEnabled() && state.failedArt != GetWantedArt())
		{
			state.failedArt = GetWantedArt();
			++state.sourceGeneration;
		}
		// Another season: its terrain and scenery art (EXPORT_SEASON) in place of this one's, as X-Plane reloads them
		if (state.root != 0 && state.season != LibraryManager::GetSeason())
		{
			SEDX_CORE_INFO_TAG(LOG_TAG, "{}: the season changed, loading the terrain again", state.name);
			TryToChange(state, [&state] { LoadAgain(state); });
		}
		if (Renderer::GetFeatures().water != state.waterShown)
			ShowWater(state, Renderer::GetFeatures().water);

		const bool wanted = IsSceneryEnabled() && state.root != 0;
		if (wanted == state.sceneryShown && (!wanted || (state.sceneryAutogen == IsAutogenEnabled() && state.sceneryTrees3d == Renderer::GetFeatures().trees3d)))
			return;
		if (wanted)
			TryToChange(state, [&state] { BuildScenery(state); });
		else
			ClearScenery(state);
	}

	void SceneTerrain::Shutdown()
	{
		Unload();
		GetState().scenery.reset();
	}
}

// -------------------------------------------------------
