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
 * xp_overlay.h
 * -------------------------------------------------------
 * Created: 18/10/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_apt.h"
#include "xp_apt_geometry.h"
#include "xp_assets.h"
#include "xp_autogen.h"
#include "xp_dsf.h"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * Turns DSF overlay placements (and the textured parts of an apt.dat) into geometry in the airport's local frame:
	 * draped polygons, painted lines, forests and facades become textured meshes; objects and object strings become
	 * placements for the OBJ8 loader. Standard library only, so it can run (and be tested) without the engine; the
	 * scene layer uploads the meshes and loads the textures.
	 */

	/* @brief What an overlay mesh came from. */
	enum class OverlayKind : uint8_t
	{
		DrapedPolygon,	// .pol
		Line,			// .lin
		Forest,			// .for
		Facade,			// .fac
		Autogen,		// .agp ground tile
		Pavement,		// apt.dat taxiway / apron with a library texture (placement = pavement index)
		Runway,			// apt.dat runway with a library texture (placement = runway index)
		Helipad,		// apt.dat helipad with a library texture (placement = helipad index)
		PaintedLine,	// apt.dat linear feature with a library .lin (placement = feature index)
		PavementLine,	// apt.dat pavement edge line with a library .lin (placement = pavement index)
		Road,			// .net road segment (placement = index into DsfFile::roads)
		Beach,			// .bch strip along a shore
		BlastPad		// apt.dat runway's blast pads with the library's blastpad texture and chevrons (placement = runway index)
	};

	const char *GetOverlayKindName(OverlayKind kind);

	struct OverlayVertex
	{
		float x = 0.0f, y = 0.0f, z = 0.0f;
		float u = 0.0f, v = 0.0f;
		float nx = 0.0f, ny = 1.0f, nz = 0.0f;
		float tx = 0.0f, tz = 0.0f;			// Ground direction u increases along here (lines bend); 0, 0: the mesh's tangentX / Z
	};

	/* @brief How an overlay mesh's texture is read (the draped-polygon shader paths). */
	enum class OverlayShading : uint8_t
	{
		Plain,			// The texture as mapped
		Tiled,			// A RUNWAY_TILE / TEXTURE_TILE atlas: each tile-sized cell shows the tile its mapping texel names (UVs span the whole atlas)
		Markings		// A RUNWAY_MARKINGS atlas: R paint in the mesh color, G a border darkened by color[3]
	};

	/* @brief A decal drawn with an overlay mesh (PolygonDecal with its texture resolved). */
	struct OverlayDecal
	{
		bool normal = false;
		float scaleS = 1.0f;					// Repeats per unit of the mesh's UVs
		float scaleT = 1.0f;
		float strength = 1.0f;
		float gain = 1.0f;
		DecalKeys keys;							// Detail decals: how strongly they apply per texel
		std::filesystem::path texture;
	};

	/* @brief A 3D tree to plant (X-Plane 12 forests whose trees have MESH_3D steps; XPlane::Forest3d draws them). */
	struct OverlayTree3d
	{
		int tree = 0;							// Index into the forest's trees
		float x = 0.0f;							// Local meters
		float y = 0.0f;							// The ground under it (set where the forest is placed on the terrain)
		float z = 0.0f;
		float yaw = 0.0f;						// Radians
		float height = 0.0f;					// Meters
	};

	/* @brief A textured mesh ready for upload. */
	struct OverlayMesh
	{
		OverlayKind kind = OverlayKind::DrapedPolygon;
		std::string name;
		std::string resource;					// Virtual / relative path of the asset it came from
		uint32_t placement = 0;					// Index of the DSF polygon it came from (or the apt.dat row)
		std::vector<OverlayVertex> vertices;
		std::vector<uint32_t> indices;			// Counter-clockwise seen from outside / above
		std::filesystem::path texture;			// Empty: draw with color
		float color[4] = { 0.6f, 0.6f, 0.6f, 1.0f };	// Used without a texture, or as a tint
		bool cutout = false;					// Alpha test at cutoff (trees, fences, lines)
		float cutoff = 0.5f;
		bool blended = false;					// Alpha blend (translucent polygons)
		bool twoSided = true;
		Bounds2 bounds;

		// Draped-polygon shading (runway / taxiway art)
		OverlayShading shading = OverlayShading::Plain;
		int tilesX = 1;							// Tiled: the atlas's tiles
		int tilesY = 1;
		std::filesystem::path tileMap;			// Tiled: mapping texture (empty: cells pick tiles at random)
		int tileMapWidth = 0;					// Cells the mapping texture covers before it repeats
		int tileMapHeight = 0;
		float metersPerU = 1.0f;				// Meters one unit of u / v covers (decals keep square texels on non-square atlases)
		float metersPerV = 1.0f;
		float tangentX = 1.0f;					// Ground direction u increases along (x, z), for normal decals
		float tangentZ = 0.0f;
		std::vector<OverlayDecal> decals;

		// Forests: the .for file and the trees drawn in 3D near the camera (the billboards above stand in farther out)
		std::filesystem::path forestFile;
		std::vector<OverlayTree3d> trees3d;

		// X-Plane material (the .pol's TEXTURE_NORMAL, NORMAL_METALNESS, SPECULAR, SUPER_ROUGHNESS; xp_material.slang)
		std::filesystem::path textureNormal;	// Empty: no normal map (the surface keeps a plain matte material)
		float normalRatio = 1.0f;
		bool normalMetalness = false;
		float specular = 1.0f;
		float superRoughness = 0.0f;

		// Weather receptivity (the .pol's WEATHER / WEATHER_TRANSPARENT / SNOW_ALBEDO_LUMA; weather.slang)
		std::filesystem::path weatherMask;		// Empty: none
		bool weatherTransparent = false;
		bool hasSnowAlbedoLuma = false;
		float snowAlbedoLuma[2] = {};
	};

	/**
	 * Airport light placements (OverlayObject::Source::AirportLights) name the apt.dat row they belong to: its index,
	 * with one of these bits for pavement edge lights or runway lights (neither: a linear feature's lights).
	 */
	constexpr uint32_t AIRPORT_LIGHTS_PAVEMENT_EDGE = 0x80000000u;
	constexpr uint32_t AIRPORT_LIGHTS_RUNWAY = 0x40000000u;
	constexpr uint32_t AIRPORT_LIGHTS_INDEX_MASK = 0x3FFFFFFFu;	// Row indices up to 2^30 - 1, far beyond any apt.dat
	static_assert(((AIRPORT_LIGHTS_PAVEMENT_EDGE | AIRPORT_LIGHTS_RUNWAY) & AIRPORT_LIGHTS_INDEX_MASK) == 0 &&
		(AIRPORT_LIGHTS_PAVEMENT_EDGE & AIRPORT_LIGHTS_RUNWAY) == 0, "airport light placement flags overlap the row index");

	/* @brief An OBJ8 to place through the object loader. */
	struct OverlayObject
	{
		enum class Source : uint8_t
		{
			Dsf,			// OBJECT placement in the DSF
			String,			// Along a .str
			Facade,			// Attached to a facade segment
			Autogen,		// On an .agp tile
			AirportLights,	// apt.dat light string, through the library's .str
			Jetway			// apt.dat 1500 row's animated jetway (placement: the row's index)
		};

		Source source = Source::Dsf;
		std::filesystem::path file;
		std::string resource;					// As named by the DSF / string / autogen
		std::string name;
		double x = 0.0, y = 0.0, z = 0.0;		// Local meters; y above the ground (or, msl, meters above sea level)
		float heading = 0.0f;					// True degrees
		uint32_t placement = 0;
		bool msl = false;						// y is an elevation above sea level (DSF objects placed MSL)
		bool graded = false;					// Autogen OBJ_GRADED: y above the ground under (groundX, groundZ), not under itself
		double groundX = 0.0, groundZ = 0.0;
		// Values this placement's own datarefs hold (a jetway's parked pose), as the sim gives each jetway its own;
		// the datarefs not named here follow the editor's shared table
		std::vector<std::pair<std::string, float>> datarefs;
	};

	struct OverlayBuild
	{
		std::vector<OverlayMesh> meshes;
		std::vector<OverlayObject> objects;
		std::vector<std::string> warnings;		// Assets that couldn't be resolved or parsed (deduplicated)
		uint32_t culled = 0;					// Placements outside the area of interest
		uint32_t unsupported = 0;				// Placements of asset kinds not drawn (.ags, .agb autogen)
	};

	/* @brief Finds the file behind an asset path: a library virtual path or a path relative to the scenery pack. */
	using AssetResolver = std::function<std::filesystem::path(std::string_view path)>;

	/**
	 * @class OverlayBuilder
	 * @brief Builds overlay geometry. Parsed assets are cached per path for the builder's lifetime, so one builder
	 * should serve a whole airport.
	 */
	class OverlayBuilder
	{
	public:
		struct Options
		{
			Bounds2 area;						// Local-space area of interest; placements outside it (plus margin) are culled when valid
			double areaMargin = 1500.0;			// Meters
			double maxObjects = 20000;
			double bezierSegment = 2.0;			// Meters per straight piece of a curve
			bool drawForests = true;
			bool drawFacades = true;
			bool drawLines = true;
			bool drawPolygons = true;
			bool drawRoads = true;
			bool drawBeaches = true;
			bool drawAutogen = true;			// .ags / .agb polygons (.agp points follow placeObjects)
			int autogenObjectLevel = 5;			// AutogenLayoutOptions::objectLevel
			bool placeObjects = true;
			bool placeStrings = true;
			uint32_t forestTreeLimit = 40000;	// Trees per forest polygon

			/**
			 * Where a forest's trees may stand (local meters): false leaves that tree out (X-Plane applies forest
			 * exclusions tree by tree). Null: anywhere in the polygon. With a valid area, trees are only planted
			 * within it (plus margin).
			 */
			std::function<bool(const Point2 &point)> keepTree;

			/**
			 * Where autogen may put a tile, object or facade (local meters): false leaves it out (the airport's grounds,
			 * the edge of the terrain). Null: anywhere. Autogen trees go through keepTree.
			 */
			std::function<bool(const Point2 &point)> keepAutogen;

			/**
			 * Height above the ground for a draped LAYER_GROUP (name, offset), so the scene can slot DSF polygons
			 * between its own apt.dat layers. Null: a built-in spacing.
			 */
			std::function<float(std::string_view group, int offset)> layerHeight;

			/**
			 * BuildAirportSurfaces only: which apt.dat rows to build, by the kind and index their meshes carry (Pavement and
			 * PavementLine: pavement index, Runway, Helipad, PaintedLine: feature index). Null: every row. Lets an editor
			 * rebuild just the rows it changed. A runway's BlastPad meshes come with it (asked as Runway).
			 */
			std::function<bool(OverlayKind kind, uint32_t index)> elementFilter;
		};

		OverlayBuilder(AssetResolver resolver, GeoProjection projection);

		/* @brief Converts every placement of a tile. */
		void Build(const DsfFile &dsf, const Options &options, OverlayBuild &out);

		/**
		 * @brief Textured apt.dat surfaces: pavement and runways with the library's pavement .pol textures (by surface
		 * code), painted lines and light strings with the library's .lin / .str assets.
		 * Where runways cross, the higher-ranked one is on top (GetRunwayRanks): its surface GetRunwaySurfaceLift() higher,
		 * the others' markings cut away inside it.
		 * @param pavementHeights Y of each pavement (file order), runwayHeight the runways' (rank 0), lineHeight the lines'.
		 * These are layer heights, which the meshes keep (the scene draws them GetDrapeLift() of it up); inset light
		 * fixtures stand on the lines where they are drawn, GetDrapeLift(lineHeight) above the ground.
		 */
		void BuildAirportSurfaces(const AptAirport &airport, const std::vector<float> &pavementHeights, float runwayHeight, float lineHeight, const Options &options, OverlayBuild &out);

		/* @brief Objects along a path at a spacing (the .str asset's objects, cycled), with its lateral offset. */
		void PlaceObjectString(const ObjectStringAsset &asset, const std::filesystem::path &assetFile, std::string_view resource, const std::vector<Point2> &path, bool closed, double spacing, float y, uint32_t placement, OverlayBuild &out, OverlayObject::Source source = OverlayObject::Source::String);

		// Asset caches (nullptr when the asset couldn't be loaded; the warning is recorded once)
		const PolygonAsset *GetPolygon(std::string_view path, std::filesystem::path *file, OverlayBuild &out);
		const LineAsset *GetLine(std::string_view path, std::filesystem::path *file, OverlayBuild &out);
		const ObjectStringAsset *GetString(std::string_view path, std::filesystem::path *file, OverlayBuild &out);
		const ForestAsset *GetForest(std::string_view path, std::filesystem::path *file, OverlayBuild &out);
		const FacadeAsset *GetFacade(std::string_view path, std::filesystem::path *file, OverlayBuild &out);
		const AutogenAsset *GetAutogen(std::string_view path, std::filesystem::path *file, OverlayBuild &out);
		const RoadNetworkAsset *GetRoadNetwork(std::string_view path, std::filesystem::path *file, OverlayBuild &out);
		const DecalLibraryAsset *GetDecalLibrary(std::string_view path, std::filesystem::path *file, OverlayBuild &out);
		const BeachAsset *GetBeach(std::string_view path, std::filesystem::path *file, OverlayBuild &out);

		/**
		 * @brief A draped mesh's shading from its .pol: RUNWAY_TILE atlas and mapping texture, the decals of its rows
		 * and DECAL_LIB library. Call after the geometry is appended (UVs must already use GetPolygonUvScale's scale).
		 */
		void ApplyPolygonShading(OverlayMesh &mesh, const PolygonAsset &asset, const std::filesystem::path &assetFile, OverlayBuild &out);

		/**
		 * @brief A painted line's material from its .lin, like ApplyPolygonShading: its alpha (blended unless NO_BLEND /
		 * NO_ALPHA), normal map, gloss, weather and the decals of its rows and DECAL_LIB. Call after AppendLinePaint.
		 */
		void ApplyLineShading(OverlayMesh &mesh, const LineAsset &asset, const std::filesystem::path &assetFile, OverlayBuild &out);

		/* @brief Meters one texture repeat covers along s and t: SCALE, or SCALE x tiles for TEXTURE_TILE atlases (one tile per SCALE). */
		static void GetPolygonUvScale(const PolygonAsset &asset, float &scaleS, float &scaleT);

		/* @brief A road segment's path in local meters: its curves (one control point: quadratic, two: cubic) flattened. */
		void FlattenRoad(const DsfRoadSegment &segment, std::vector<Point2> &out, const Options &options) const;

		/* @brief Library .pol WorldEditor pairs with an apt.dat surface code ("lib/airport/ground/pavement/asphalt/strips.pol"), empty when the family has none. */
		static std::string GetSurfaceLibraryPolygon(int surface);

		/**
		 * @brief Library .pol X-Plane 12 draws an apt.dat surface with ("lib/airport/default_runways/asphalt/runway.pol"):
		 * kind Runway, Pavement (taxiway) or Helipad; empty for other kinds and for families it has no polygon for here.
		 * Scenery packs replace these (AEP does), so drawing through them shows what the user's X-Plane shows.
		 */
		static std::string GetRunwayLibraryPolygon(int surface, OverlayKind kind);

		/**
		 * @brief Library .pol X-Plane 12 draws a runway's blast pads with ("lib/airport/default_runways/asphalt/blastpad.pol"):
		 * the runway's family and variant, as GetRunwayLibraryPolygon; empty when it has no runway polygon for the surface.
		 * X-Plane's own are the runway's texture in LAYER_GROUP shoulders (under the taxiways) with yellow RUNWAY_MARKINGS.
		 */
		static std::string GetBlastPadLibraryPolygon(int surface);

		/* @brief Library .lin for an apt.dat painted line code (1..59), empty when unknown. */
		static std::string GetLineLibraryPath(int lineType);

		/**
		 * @brief Library .str prefix for an apt.dat light string code (101..108), empty when unknown. fixtures: X-Plane 12's
		 * "slow" set, whose objects carry the inset / elevated fixture as well as its lights; else the "fast" set, lights only
		 * (nothing to see by day).
		 */
		static std::string GetLightStringLibraryPath(int lightType, bool fixtures = true);

		/**
		 * @brief The light string library path to draw: the fixtures, or the light-only set when the library has no fixtures
		 * (then a warning in out, once, when out is given: those lights show nothing by day).
		 */
		std::string ResolveLightStringLibraryPath(int lightType, OverlayBuild *out = nullptr);

		/* @brief Spacing in meters X-Plane uses for an apt.dat light string code. */
		static double GetLightStringSpacing(int lightType);

		/**
		 * @brief A runway's lights from its apt.dat row, laid out with the library's light fixtures
		 * (lib/airport/lights/slow/...), which carry the inset or elevated fixture as well as its lights. FAA spacing and
		 * colors (ASSUMPTION: X-Plane's own layout is in the simulator, not the library; calibrate against its night shots):
		 * - Edge lights (row 100's code: LIRL / MIRL / HIRL) every 200 ft just off both edges: white, yellow toward
		 *   traffic in the last 2000 ft (or half) of an instrument end, red toward traffic before a displaced threshold.
		 * - Centerline lights every 50 ft, 2 ft right of the centerline from end 0: white, alternating red / white in the last
		 *   3000 ft, red in the last 1000 ft.
		 * - Touchdown zone barrettes (3 lights, 5 ft apart, inner light 36 ft out) every 100 ft for 3000 ft (or half).
		 * - Threshold bars (green toward landing traffic, red end lights toward the other way) and REILs.
		 * Inset fixtures stand at insetHeight (over the runway's drape), elevated ones on the ground.
		 * Their placement is runway index | AIRPORT_LIGHTS_RUNWAY.
		 */
		void PlaceRunwayLights(const AptRunway &runway, uint32_t index, float insetHeight, OverlayBuild &out);

		/**
		 * @brief Tire rubber in a paved runway's touchdown zones (lib/airport/default_runways/rubber.pol), as one mesh of
		 * kind Runway named "<runway> rubber". The texture is four 7.5 m streak columns, 30 m long: a fade (dense at its
		 * top), two dense ones and a light one. From past each threshold (5% of the landing length, 40-300 m: its bars
		 * stay clean) along the landing direction, rows of 30 m tiles cover
		 * the central 60% of the width in column-wide strips: the fade first (sparse toward the threshold), dense columns,
		 * then lighter ones, and the fade reversed at the far end. ASSUMPTION: X-Plane generates rubber itself; length
		 * and width are fitted by eye to its KGON / KORD reference shots. Nothing for unpaved or short runways.
		 */
		void AppendRunwayRubber(const AptRunway &runway, uint32_t index, const Options &options, OverlayBuild &out);

		/**
		 * @brief A 1500 row's jetway as X-Plane 12 draws it: the library's animated jetway object for its style and size
		 * (GetJetwayObjectPath) at the row's rotunda, along its tunnel heading, parked by its own datarefs
		 * (GetJetwayDatarefs). Source Jetway, placement = the row's index. The DSF only holds the fixed rotunda facade.
		 * @param origin, heading Where the row puts the rotunda (local meters) and the tunnel's true heading.
		 * @return False, with a warning, when the style / size has no object or the library doesn't have it.
		 */
		bool PlaceJetway(const AptJetway &jetway, uint32_t index, Point2 origin, double heading, OverlayBuild &out);

	private:
		template<typename Asset>
		struct Cached
		{
			std::unique_ptr<Asset> asset;		// Null when loading failed
			std::filesystem::path file;
		};

		template<typename Asset>
		const Asset *GetCached(std::map<std::string, Cached<Asset>> &cache, std::string_view path, std::filesystem::path *file, OverlayBuild &out,
			bool (*load)(const std::filesystem::path &, Asset &, std::string *), const char *what);

		void Warn(OverlayBuild &out, const std::string &message);
		float Height(const Options &options, std::string_view group, int offset) const;

		/* @brief "lib/airport/default_runways/<family>/<role><variant>.pol" for a surface code, empty for unpaved families. */
		static std::string GetDefaultRunwayPolygon(int surface, std::string_view role);

		/**
		 * @brief A runway's blast pads past its ends, with their chevrons over them (BuildAirportSurfaces): X-Plane 12's
		 * blastpad polygon for the surface, else the runway's own (runwayAsset, read from runwayFile as runwayResource).
		 */
		void AppendBlastPads(const AptRunway &runway, uint32_t index, const PolygonAsset &runwayAsset, const std::filesystem::path &runwayFile, const std::string &runwayResource, const Options &options, OverlayBuild &out);

		/* @brief Adds an asset's decal rows (paths relative to assetFile) and its DECAL_LIB library's decals to a mesh. */
		void AddDecals(OverlayMesh &mesh, const std::vector<PolygonDecal> &decals, const std::string &library, const std::filesystem::path &assetFile, OverlayBuild &out);

		/* @brief The resolver, with its answers remembered per path (thousands of placements share a few objects). */
		std::filesystem::path ResolveFile(std::string_view path);
		bool InArea(const Options &options, const Point2 &point) const;
		bool PolygonInArea(const Options &options, const std::vector<std::vector<Point2>> &rings) const;
		/* @brief Local polyline of a winding; with curves, each point's control is planes controlPlane, controlPlane + 1 (lon, lat). */
		void FlattenWinding(const std::vector<DsfPoint> &winding, bool closed, bool bezier, std::vector<Point2> &out, const Options &options, size_t controlPlane = 2) const;

		void BuildDrapedPolygon(const DsfPolygonPlacement &placement, uint32_t index, const std::string &resource, const Options &options, OverlayBuild &out);
		void BuildLine(const DsfPolygonPlacement &placement, uint32_t index, const std::string &resource, const Options &options, OverlayBuild &out);
		void BuildForest(const DsfPolygonPlacement &placement, uint32_t index, const std::string &resource, const Options &options, OverlayBuild &out);
		void BuildFacade(const DsfPolygonPlacement &placement, uint32_t index, const std::string &resource, const Options &options, OverlayBuild &out);
		void BuildString(const DsfPolygonPlacement &placement, uint32_t index, const std::string &resource, const Options &options, OverlayBuild &out);
		void BuildAutogen(const DsfObjectPlacement &placement, uint32_t index, const std::string &resource, const Options &options, OverlayBuild &out);
		void BuildRoad(const DsfRoadSegment &segment, uint32_t index, const std::string &resource, const Options &options, OverlayBuild &out);
		void BuildBeach(const DsfPolygonPlacement &placement, uint32_t index, const std::string &resource, const Options &options, OverlayBuild &out);
		void BuildAutogenPolygon(const DsfPolygonPlacement &placement, uint32_t index, const std::string &resource, const Options &options, OverlayBuild &out);

		/* @brief An autogen layout as meshes (ground tiles, trees), objects and facades. */
		void EmitAutogen(const AutogenLayout &layout, const AutogenAsset &asset, const std::filesystem::path &assetFile, const std::string &resource, uint32_t index,
						 const Options &options, OverlayBuild &out);

		/* @brief A tree of a forest's layer (any tree when the layer has none), a width (0: its own height range) and yaw. */
		void AppendForestTree(OverlayMesh &mesh, const ForestAsset &forest, int layer, const Point2 &at, float width, double yawRadians, uint32_t &seed) const;

		AssetResolver m_Resolver;
		GeoProjection m_Projection;
		std::map<std::string, Cached<PolygonAsset>> m_Polygons;
		std::map<std::string, Cached<LineAsset>> m_Lines;
		std::map<std::string, Cached<ObjectStringAsset>> m_Strings;
		std::map<std::string, Cached<ForestAsset>> m_Forests;
		std::map<std::string, Cached<FacadeAsset>> m_Facades;
		std::map<std::string, Cached<AutogenAsset>> m_Autogens;
		std::map<std::string, Cached<RoadNetworkAsset>> m_Roads;
		std::map<std::string, Cached<DecalLibraryAsset>> m_DecalLibraries;
		std::map<std::string, Cached<BeachAsset>> m_Beaches;
		// Warnings already given: each goes into one OverlayBuild in the builder's life, however many rows hit it. Not
		// cleared per build on purpose: SceneAirports makes a new builder for each full airport build and reuses this
		// one only for row rebuilds, which report no warnings
		std::map<std::string, bool> m_Warned;
		std::map<std::string, std::filesystem::path> m_Resolved;
		uint32_t m_Seed = 12345;
	};

	// -------------------------------------------------------
	// Geometry helpers shared with the airport scene

	/**
	 * @brief Appends a flat textured polygon (rings[0] outline, holes after) at height y. UVs: local meters from origin / scale,
	 * rotated by headingDegrees (v runs along the heading, u to its right). Records the u direction as the mesh's tangent.
	 */
	void AppendTexturedPolygon(OverlayMesh &mesh, const std::vector<std::vector<Point2>> &rings, float y, float scaleS, float scaleT, double headingDegrees, Point2 origin = Point2{});

	/* @brief Where a RUNWAY_MARKINGS atlas keeps one marking: texture rectangle (X-Plane UVs, v up) and its paint inside it. */
	struct RunwayMarkingSprite
	{
		float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;		// The quad's texture rectangle (paint plus its border)
		float paintWidth = 0.0f, paintLength = 0.0f;			// Fraction of the rectangle the paint covers across / along
	};

	enum class RunwayMarking : uint8_t
	{
		ThresholdBar,		// One of the threshold stripes along the runway
		TouchdownBar, AimingPoint, Centerline, EdgeStripe, Glyph,
		CrossBar,			// The threshold bar across the runway (FAA's "threshold bar", ICAO's transverse stripe)
		EndBar,				// The narrow bar across the runway end before a displaced threshold
		Arrow,				// A displaced threshold's centerline arrow, shaft and head, pointing up the atlas
		Arrowhead			// An arrowhead alone, pointing up the atlas
	};

	/**
	 * @brief The atlas rectangle of a marking. The layout is shared by X-Plane 12's RWY_markings_*.dds and add-on atlases
	 * such as AEP's (same proportions at any size): 1-9, 0, L, R, C across the top, threshold / touchdown / aiming point
	 * bars, centerline / edge stripes, the two cross bars, the arrow and the arrowhead below. glyph: '0'..'9', 'L', 'R',
	 * 'C' (Glyph only). The cross bars, arrow and arrowhead were checked in X-Plane 12's four RWY_markings atlases
	 * (_1, _2 and their _worn versions), not in add-on ones.
	 */
	RunwayMarkingSprite GetRunwayMarkingSprite(RunwayMarking marking, char glyph = '1');

	/**
	 * @brief Appends the painted markings of an apt.dat runway (per end, by its 100-row marking code): threshold bars,
	 * designator, touchdown zone and aiming points, centerline dashes and edge stripes, as quads at height y with UVs
	 * into a RUNWAY_MARKINGS atlas. Where pavement comes before an end's threshold (a blast pad, or a displaced
	 * threshold's area) also the threshold bar across the runway at the threshold, with the threshold stripes drawn on
	 * from just behind it; where the threshold is displaced, a narrow bar across the runway end, the arrows along the
	 * centerline and the row of arrowheads before the threshold bar. Threshold bars (2.0 m on a 3.5 m pitch, as many as
	 * fit the width), edge stripes (1.1 - 1.25 m, flush with the runway edges) and the markings before a threshold are
	 * laid out as X-Plane 12 draws them, the rest with FAA / ICAO dimensions. False when the runway has no markings.
	 */
	bool AppendRunwayMarkings(OverlayMesh &mesh, const AptRunway &runway, const GeoProjection &projection, float y);

	/**
	 * @brief Appends the chevrons painted on an apt.dat runway's blast pads, at height y with UVs into a RUNWAY_MARKINGS
	 * atlas (its edge stripe): 1.25 m stripes (the atlas's paint, as X-Plane 12's measure) at 45 degrees from a point on the
	 * centerline out to the pad's edges, pointing at the runway, the first at the runway end and one every 30.48 m (100 ft)
	 * after it while its point fits on the pad (FAA AC 150/5340-1's layout; X-Plane 12's reference shots at KGON, KBTV and
	 * KPVD agree). Clipped to each pad, so they never
	 * reach onto the runway. False when neither end has a blast pad.
	 */
	bool AppendBlastPadMarkings(OverlayMesh &mesh, const AptRunway &runway, const GeoProjection &projection, float y);

	/**
	 * @brief Which runway is on top where runways cross: each runway's rank, 0 for the bottom one. The top runway's surface
	 * and markings go on straight through an intersection; the other runway's markings stop at its edges and go on past
	 * them (ICAO Annex 14 5.2.1.3, FAA AC 150/5340-1). Ranked by: paved over unpaved, then approach class from the
	 * markings of the more important end (precision, non-precision, visual, none; FAA, UK and EASA codes alike), then the
	 * earlier row on top, as apt.dat layers pavement. Transparent runways draw nothing and rank lowest.
	 * ASSUMPTION: X-Plane doesn't document how it layers crossing runways; this is the painted-marking rule.
	 */
	std::vector<uint32_t> GetRunwayRanks(const std::vector<AptRunway> &runways);

	/**
	 * @brief How far a runway's surface sits above the airport's runway height for its rank (GetRunwayRanks): up to
	 * 0.1 mm a rank and under 0.8 mm in all (up to 200 runways), so the top runway's surface covers the others where they
	 * cross and every runway stays under the DSF "runways" layer group. 0 for rank 0.
	 * The crossing is decided by the drape order taken from this height before draping (airport-relative, under 0.4 m),
	 * not by depth: drapes don't depth-test each other in the g-buffer pass. So a rank step is never under 4 um, twice
	 * the drape order's 2 um resolution (Renderable::MakeDrapeOrder), whatever the airport's elevation. Past 200 runways
	 * that floor wins over the 0.8 mm span and the top ones reach into the DSF "runways" group's heights; the order of
	 * the runways themselves stays right (no airport comes near: the most in X-Plane 12's Global Airports is 17, KEDW).
	 */
	float GetRunwaySurfaceLift(uint32_t rank, size_t runways);

	/**
	 * @brief How high above the ground a drape is drawn for its layer height: its place in the drape stack (apt.dat
	 * pavement order, LAYER_GROUP, runway ranks), which Renderable::MakeDrapeOrder orders the drapes by. Layer heights
	 * reach half a meter, and a drape drawn at its layer height buried the bases of objects standing on the terrain
	 * under it that deep; this keeps the whole stack within 6 cm. Layer heights under 0 count as 0.
	 * The g-buffer pass draws drapes painter's-style by their order, but the height still matters in two places:
	 * - The terrain: the g-buffer pass tests drapes against its depth. 1 cm at the bottom, the lift terrain border
	 *   patches always had: at 1 mm, pavement several kilometers out (KDEN from the air) broke up into the terrain.
	 * - Drapes over drapes: the blended texels of a drape are drawn in the forward pass and depth-tested against the
	 *   opaque drapes under them, whose depth the drape depth pass wrote. The rank nudge there is a few float steps,
	 *   while drapes over one spot were measured up to 0.2 mm off their layers (KGON's runway crossing), so layers must
	 *   stay further apart than that: a tenth of the layer height keeps a runway's markings 0.8 mm over it. At a
	 *   fiftieth, the blended edges of KGON's touchdown markings broke up under the runway surface.
	 * About 3.7 cm for KHVN's DSF markings (its sign bases), 5 cm for the markings of the busiest airports, 6 cm at the
	 * top of the stack (taxi routes, 0.5 m).
	 */
	float GetDrapeLift(float layerHeight);

	/* @brief Moves draped vertices from their layer heights (y) to the heights they are drawn at (GetDrapeLift). */
	void ApplyDrapeLift(std::vector<OverlayVertex> &vertices);

	/**
	 * @brief Removes what lies inside a convex polygon (local meters, either winding) from a mesh: triangles partly inside
	 * are cut along its edges into convex pieces with their attributes interpolated, triangles wholly inside go, and
	 * so do vertices nothing uses any more (the bounds follow). False when nothing was inside. Valid mesh bounds are
	 * trusted to hold every vertex (AddVertex keeps them so): bounds that miss the cut return false at once.
	 */
	bool CutOutConvex(OverlayMesh &mesh, const std::vector<Point2> &polygon);

	/* @brief Appends a textured ribbon along a path: u spans [s1, s2] across, v runs along the path (meters / scaleT). */
	void AppendTexturedRibbon(OverlayMesh &mesh, const std::vector<Point2> &path, bool closed, float y, float width, float s1, float s2, float scaleT, bool mirror);

	/**
	 * @brief Appends a textured band along an open path between two lateral offsets (meters, right of travel positive):
	 * u runs from sLeft to sRight across, v along the path (meters / scaleT). Corners are mitered.
	 */
	void AppendOffsetRibbon(OverlayMesh &mesh, const std::vector<Point2> &path, float y, float left, float right, float sLeft, float sRight, float scaleT);

	/**
	 * @brief Appends a .lin along a path the way X-Plane draws it: every S_OFFSET row (lowest layer first, so later rows
	 * paint over earlier ones) as its own strip, with the path running through the row's center pixel (sm): the s1 edge
	 * lies (sm - s1) * SCALE right of travel, the s2 edge (s2 - sm) * SCALE left. Open lines get their START_CAP /
	 * END_CAP rows at the ends; MIRROR runs the texture back and forth, ALIGN ends it on a whole fraction of a repeat.
	 */
	void AppendLinePaint(OverlayMesh &mesh, const LineAsset &asset, const std::vector<Point2> &path, bool closed, float y);

	/**
	 * @brief Appends a .bch beach along a shore the way the DSF gives it: each point's type for the edge starting there
	 * (0: no beach), the water on the left of travel (rings run counter-clockwise around lakes). Each run of one type is
	 * laid with that type's TILE pieces one after another (picked at random with the seed), SIZE_X / SCALE_X meters a
	 * pixel along the shore and SIZE_Y / SCALE_Y across it, from the water edge across the shoreline (the path) to the
	 * land edge. Transition pieces aren't drawn. UVs are X-Plane's (pixels / SCALE).
	 * @return Runs drawn.
	 */
	uint32_t AppendBeach(OverlayMesh &mesh, const BeachAsset &asset, const std::vector<Point2> &path, const std::vector<int> &types, bool closed, float y, uint32_t seed);

	/* @brief Resamples a polyline (open or closed) at a spacing: positions and headings (degrees) along it. */
	void ResamplePath(const std::vector<Point2> &path, bool closed, double spacing, double startOffset, std::vector<Point2> &outPoints, std::vector<double> &outHeadings);
}

// -------------------------------------------------------
