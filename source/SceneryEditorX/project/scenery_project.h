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
 * scenery_project.h
 * -------------------------------------------------------
 * Created: 18/10/2026
 * -------------------------------------------------------
 */
#pragma once
#include <SceneryEditorX/environment/environment_state.h>
#include <SceneryEditorX/xplane/xp_apt.h>
#include <SceneryEditorX/xplane/xp_library.h>
#include <SceneryEditorX/xplane/xp_sign_kit.h>
#include <SceneryEditorX/xplane/xp_terrain_edit.h>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::ProjectFile
{
	/**
	 * A Scenery Editor X project: an X-Plane 12 scenery pack (airports and overlay placements) or a custom asset
	 * library (library.txt exports), held in memory the same way whichever file it came from:
	 *
	 *  - .edX  JSON text, deterministic and diff-friendly so projects live in git repositories (project_edx.h)
	 *  - .sex  binary serialization, checksummed chunks, the fast path and the edit cache's format (project_sex.h)
	 *  - earth.wed.xml  WorldEditor projects, converted both ways (project_wed.h)
	 *
	 * Positions are WGS84 latitude / longitude in decimal degrees (north and east positive), elevations meters,
	 * headings true degrees clockwise from north. Standard library only, so every format is unit tested without the engine.
	 */

	/* @brief Version of the project data model (both file formats carry it). */
	inline constexpr int FORMAT_VERSION = 1;

	inline constexpr const char *EDX_EXTENSION = ".edX";
	inline constexpr const char *SEX_EXTENSION = ".sex";
	inline constexpr const char *WED_FILE_NAME = "earth.wed.xml";

	/* @brief What the project is for. */
	enum class ProjectKind : uint8_t
	{
		Scenery,	// A scenery pack: airports, objects, polygons...
		Library		// A custom asset library: library.txt exports of the pack's art
	};

	const char *GetProjectKindName(ProjectKind kind);

	/* @brief The "Project" header. */
	struct ProjectInfo
	{
		std::string name;
		std::string uuid;					// Stable identity, set once when the project is created
		ProjectKind kind = ProjectKind::Scenery;
		std::string editorVersion;			// Editor that saved it last
		std::string xplaneVersion;			// X-Plane version the scenery targets ("12.1.4-r3")
		std::string created;				// ISO 8601 UTC ("2026-10-18T12:00:00Z")
		std::string modified;				// ISO 8601 UTC, updated only when a save changes the content
		std::string author;
		std::string description;
		std::string packageName;			// X-Plane scenery pack folder the project exports to
		int formatVersion = FORMAT_VERSION;
	};

	/* @brief The project's reference point (where the editor's local frame is centered). */
	struct GeoReference
	{
		double latitude = 0.0;
		double longitude = 0.0;
		double elevation = 0.0;				// Meters above mean sea level
		bool valid = false;
	};

	/* @brief A library the scenery uses (doc: "Libraries"); items point at it with "associated-library". */
	struct LibraryReference
	{
		std::string name;					// "Laminar Research Airport Scenery", "ZDP Library"
		std::string localPath;				// Its library.txt, relative to the X-Plane folder ("./Custom Scenery/ZDP_Library/library.txt")
		uint32_t entryCount = 0;			// Exports it had when the reference was recorded
		std::string uuid;
		std::string shortId;				// 8 hex digits, what items reference
	};

	/* @brief Draped item exclusion flags (DSF sim/exclude_*). */
	enum ExclusionBits : uint32_t
	{
		ExcludeObjects		= 1u << 0,
		ExcludeFacades		= 1u << 1,
		ExcludeForests		= 1u << 2,
		ExcludeBeaches		= 1u << 3,
		ExcludeRoads		= 1u << 4,
		ExcludeLines		= 1u << 5,
		ExcludePolygons		= 1u << 6,
		ExcludeStrings		= 1u << 7,
		ExcludeAll			= 0xFFu
	};

	/* @brief "objects", "facades", ... for each exclusion bit (in bit order). */
	const std::vector<std::pair<uint32_t, const char *>> &GetExclusionNames();

	/* @brief What a scene item is. */
	enum class ItemKind : uint8_t
	{
		Group,				// Folder in the hierarchy (WED_Group)
		Airport,			// Places a ProjectAirport in the hierarchy (its overlay children go below it)
		Object,				// .obj / .agp at a point
		Polygon,			// Draped .pol
		Orthophoto,			// Draped .pol with texture coordinates per node
		Line,				// .lin along a chain
		String,				// .str objects along a chain
		Forest,				// .for area, line or points
		Facade,				// .fac outline
		Autogen,			// .ags / .agb autogen string or block
		ExclusionZone,		// Rectangle (two corner nodes) excluding default scenery
		ExclusionPolygon,	// Polygon excluding default scenery
		Raw,				// WorldEditor objects this format doesn't model, kept verbatim for the round trip
		RoadNode,			// A junction of a road network (WED_RoadNode): where roads start, end and meet
		Road				// A .net road / railway / power line between two road nodes, along a bezier chain (WED_RoadEdge)
	};

	const char *GetItemKindName(ItemKind kind);

	/* @brief True for the kinds that are placed from an art asset (and carry "resource"). */
	bool HasResource(ItemKind kind);

	/* @brief True for the kinds made of node rings / chains. */
	bool HasNodes(ItemKind kind);

	/* @brief Object elevation: on the ground (draped), meters above sea level or above the ground. */
	enum class ElevationMode : uint8_t
	{
		Ground,
		Msl,
		Agl
	};

	/* @brief Forest fill: an area, a line of trees, one tree per node. */
	enum class ForestFill : uint8_t
	{
		Area,
		Line,
		Points
	};

	/**
	 * @brief A node of an item's ring or chain. Bezier handles are offsets in degrees from the node, as WorldEditor
	 * stores them: `lo` points back toward the previous node, `hi` toward the next. Unsplit nodes keep lo = -hi.
	 */
	struct GeoNode
	{
		double latitude = 0.0;
		double longitude = 0.0;
		double loLatitude = 0.0;
		double loLongitude = 0.0;
		double hiLatitude = 0.0;
		double hiLongitude = 0.0;
		bool split = false;					// The two handles are independent
		bool hasUv = false;					// Orthophoto texture coordinates
		float s = 0.0f, t = 0.0f;
		float sLo = 0.0f, tLo = 0.0f, sHi = 0.0f, tHi = 0.0f;
		int wallType = 0;					// Facade wall (0-based) of the segment starting here
		bool spawnTiles = true;				// Autogen node: tiles spawn along the segment starting here

		[[nodiscard]] bool HasLo() const { return loLatitude != 0.0 || loLongitude != 0.0; }
		[[nodiscard]] bool HasHi() const { return hiLatitude != 0.0 || hiLongitude != 0.0; }
		[[nodiscard]] bool HasBezier() const { return HasLo() || HasHi(); }

		bool operator==(const GeoNode &) const = default;
	};

	using GeoRing = std::vector<GeoNode>;

	/* @brief Free-form key / value data ("other-properties"). Values are JSON text, so any JSON value survives. */
	using PropertyList = std::vector<std::pair<std::string, std::string>>;

	/**
	 * @brief One entry of the scene hierarchy. One struct for every kind keeps the formats simple; each kind only
	 * reads and writes the fields that apply to it (see project_archive.h).
	 */
	struct SceneryItem
	{
		ItemKind kind = ItemKind::Object;
		std::string id;						// Unique and stable across saves (git diffs, references)
		std::string name;
		bool locked = false;
		bool hidden = false;

		// Art assets
		std::string resource;				// Library virtual path or a path relative to the pack ("lib/airport/...", "objects/hangar.obj")
		std::string library;				// LibraryReference::shortId providing it, empty when unknown

		// Point placements (Object)
		double latitude = 0.0;
		double longitude = 0.0;
		double altitude = 0.0;				// Meters, meaning set by elevationMode
		float heading = 0.0f;
		ElevationMode elevationMode = ElevationMode::Ground;
		int showLevel = 1;					// 1..6, X-Plane's object density setting it needs

		// Shapes: rings[0] is the outline (or the chain of a line / string, or the two exclusion zone corners), the rest holes
		std::vector<GeoRing> rings;
		bool closed = false;				// Lines and strings
		float height = 10.0f;				// Facade / autogen height (meters)
		float density = 1.0f;				// Forest density (0..1)
		ForestFill fill = ForestFill::Area;
		float spacing = 10.0f;				// String spacing (meters)
		float textureHeading = 0.0f;		// Polygon / orthophoto texture heading
		bool pickWalls = false;				// Facade: per-segment wall choice
		int spelling = 0;					// Autogen spelling
		std::string decal;					// Orthophoto decal
		float texTop = 1.0f, texBottom = 0.0f, texLeft = 0.0f, texRight = 1.0f;	// Orthophoto texture window (WorldEditor's)
		uint32_t exclusions = 0;			// ExclusionBits

		std::string airportId;				// Airport: ProjectAirport::airport.id
		std::vector<std::string> raw;		// Raw: the WorldEditor <object> elements of the subtree, verbatim

		// Roads (rings[0] runs from the start node's position to the end node's; RoadNode items use latitude / longitude)
		int roadSubtype = 1;				// Road type of the .net (its virtual types: "hwy_6/city/wet"...), 0..255
		std::string startNode;				// Ids of the RoadNode items the road starts and ends at
		std::string endNode;
		int startLayer = 0;					// Height level at each end: 0 on the ground, 1 and 2 raised (bridges)
		int endLayer = 0;

		PropertyList properties;			// "other-properties"
		std::vector<SceneryItem> children;	// Group and Airport

		[[nodiscard]] bool IsContainer() const { return kind == ItemKind::Group || kind == ItemKind::Airport; }
	};

	/* @brief An airport of the project: its apt.dat rows plus what WorldEditor keeps beside them. */
	struct ProjectAirport
	{
		XPlane::AptAirport airport;
		bool hasAtc = true;					// Header flag WorldEditor writes (X-Plane 9 era, still round-tripped)
		int sceneryId = -1;					// Scenery Gateway submission it came from, -1 when none
		PropertyList properties;			// "other-properties" (for example "MagVar")
		/* The sign kit its signs use when they name none (AptSign::kit ""): a kit id, or "" for X-Plane's own signs
		 * (what the editor writes; XPlane::XPLANE_SIGN_KIT_ID read from a file means the same) */
		std::string defaultSignKit;
	};

	/**
	 * @brief A sign kit the project uses (doc: "SignKits"). Signs (XPlane::AptSign::kit) and airports
	 * (ProjectAirport::defaultSignKit) name it by id.
	 */
	struct SignKitReference
	{
		std::string id;						// The id in its signkit.json (never XPlane::XPLANE_SIGN_KIT_ID)
		std::string name;					// Its name there, for lists while the kit can't be read
		std::string folder;					// Holds its signkit.json; relative to the project folder, '/' separated

		bool operator==(const SignKitReference &) const = default;
	};

	/** @brief What a terrain edit layer changes. */
	enum class TerrainLayerKind : uint8_t
	{
		Heights								// The ground's height (TerrainLayer::heights)
	};

	/**
	 * @brief A tile of X-Plane's terrain as it was when edits were made on it, to tell when X-Plane draws another one
	 * there. Nothing in it depends on the machine: projects are shared.
	 */
	struct TerrainTileRecord
	{
		int latitude = 0;					// Its south-west corner, whole degrees
		int longitude = 0;
		std::string pack;					// Its scenery pack, relative to X-Plane's folder, '/' separated
		uint64_t size = 0;					// XPlane::TileIdentity's: bytes of its DSF, unpacked,
		std::string checksum;				// and "crc32:89abcdef" or "md5:..."

		bool operator==(const TerrainTileRecord &) const = default;
	};

	/** @brief One layer of edits in a terrain area, on top of X-Plane's terrain and the layers below it. */
	struct TerrainLayer
	{
		std::string id;						// Unique among the layers of every area, and stable across saves
		std::string name;
		TerrainLayerKind kind = TerrainLayerKind::Heights;
		bool hidden = false;
		bool locked = false;
		XPlane::TerrainHeights heights;		// After an edit: ProjectDocument::MarkTerrainLayer

		bool operator==(const TerrainLayer &) const = default;
	};

	/** @brief An outline in which the project edits X-Plane's terrain (doc: "TerrainAreas"), with the layers of edits. */
	struct TerrainEditArea
	{
		std::string id;						// Unique among the areas, and stable across saves
		std::string name;
		XPlane::TerrainRing ring;			// Latitude / longitude, the first point not repeated
		std::vector<TerrainTileRecord> tiles;	// The tiles the edits were made on
		std::vector<TerrainLayer> layers;	// Bottom first

		/** @brief A layer by its id, or nullptr. */
		[[nodiscard]] TerrainLayer *FindLayer(std::string_view layerId);
		[[nodiscard]] const TerrainLayer *FindLayer(std::string_view layerId) const;

		bool operator==(const TerrainEditArea &) const = default;
	};

	/**
	 * @brief A named filter of the editor's X-Plane library browser, saved with the project so a team shares its views
	 * of the libraries (sidewalks, this airport's hangars, broken exports...).
	 */
	struct LibraryFilter
	{
		std::string name;
		std::string search;					// The search box's text (ImGuiTextFilter syntax: words, -excluded)
		std::vector<std::string> types;		// Asset types by file extension ("obj", "fac", "lin"...); empty: every type
		std::vector<std::string> libraries;	// Library packages by folder name; empty: every library
		bool showHidden = false;			// Private and deprecated assets too
		bool onlyMissing = false;			// Only assets whose file is missing

		bool operator==(const LibraryFilter &) const = default;
	};

	/**
	 * @brief What the editor's view hides and locks, saved with the project so it opens the way it was left (not in
	 * WorldEditor files). Each key names what it is about, so it outlives the entities that draw it: "item/<id>" a
	 * project item, "row/<airport>/<kind>/<index>" an apt.dat row, group or airport, "entity/<name>/<name>#<n>" anything
	 * else by the names on its path in the scene (#n: the nth of siblings with that name, from 0, when n > 0). A
	 * project item's lock is SceneryItem::locked, not listed here.
	 *
	 * Entity paths are as stable as the data the scene is loaded from: they name entities by the names and order they are
	 * loaded with (what the editor keeps when they were hidden or locked). If that data changes so that the names or the
	 * order of same-named siblings differ (another scenery pack version, say), a key may name another entity or none.
	 * Project items and apt.dat rows don't depend on it.
	 */
	struct ProjectViewState
	{
		std::vector<std::string> hidden;	// Hidden in the view (still exported)
		std::vector<std::string> locked;	// Locked, apart from project items

		[[nodiscard]] bool IsEmpty() const { return hidden.empty() && locked.empty(); }
		bool operator==(const ProjectViewState &) const = default;
	};

	/* @brief A whole project. */
	struct SceneryProject
	{
		ProjectInfo info;
		GeoReference datum;
		std::vector<LibraryReference> libraries;
		std::vector<ProjectAirport> airports;
		std::vector<SceneryItem> items;					// The scene hierarchy ("Assets"); top level = WorldEditor's world
		std::optional<XPlane::LibraryFile> library;		// Library projects: the library.txt being authored
		std::optional<Environment::EnvironmentState> environment;	// The world the project was last viewed in (date, weather...)
		PropertyList wedPreferences;					// WorldEditor <prefs>, kept for the round trip
		PropertyList properties;						// "other-properties"
		std::vector<LibraryFilter> libraryFilters;		// The library browser's saved filters (not in WorldEditor files)
		ProjectViewState view;							// What the editor's view hides and locks (not in WorldEditor files)
		std::vector<SignKitReference> signKits;			// Sign kits the airports' signs use (not in WorldEditor files)
		std::vector<TerrainEditArea> terrainAreas;		// Edits of X-Plane's terrain (not in WorldEditor files)

		[[nodiscard]] ProjectAirport *FindAirport(std::string_view id);
		[[nodiscard]] const ProjectAirport *FindAirport(std::string_view id) const;

		/* @brief Depth-first search of the hierarchy. */
		[[nodiscard]] SceneryItem *FindItem(std::string_view id);
		[[nodiscard]] const SceneryItem *FindItem(std::string_view id) const;

		/* @brief The children list holding an item (top level or a container's), and the item's position in it. */
		[[nodiscard]] std::vector<SceneryItem> *FindParentList(std::string_view id, size_t *index = nullptr);

		/* @brief Visits every item depth-first (parents before children). Return false to stop. */
		void ForEachItem(const std::function<bool(SceneryItem &item, int depth)> &visitor);
		void ForEachItem(const std::function<bool(const SceneryItem &item, int depth)> &visitor) const;

		[[nodiscard]] size_t CountItems() const;
		[[nodiscard]] size_t CountItems(ItemKind kind) const;

		/* @brief A LibraryReference by its short id, or nullptr. */
		[[nodiscard]] const LibraryReference *FindLibrary(std::string_view shortId) const;

		/** @brief A terrain area by its id, or nullptr. */
		[[nodiscard]] TerrainEditArea *FindTerrainArea(std::string_view id);
		[[nodiscard]] const TerrainEditArea *FindTerrainArea(std::string_view id) const;
	};

	// -------------------------------------------------------

	/* @brief A random identifier for an item: 12 lower-case hex digits ("3f9a0c41d2b7"). */
	std::string MakeItemId();

	/* @brief A random RFC 4122 version 4 UUID ("15da3863-07d1-462a-be65-3873058675f3"). */
	std::string MakeUuid();

	/* @brief Short id for a library name: 8 hex digits of its FNV-1a hash, so every machine derives the same one. */
	std::string MakeLibraryShortId(std::string_view libraryName);

	/* @brief Current UTC time, ISO 8601 with seconds ("2026-10-18T12:00:00Z"). */
	std::string GetUtcTimestamp();

	/* @brief FNV-1a 64-bit hash, for cache keys and change detection. */
	uint64_t HashFnv1a64(std::string_view bytes, uint64_t seed = 0xcbf29ce484222325ull);

	/* @brief CRC-32 (IEEE 802.3, as zlib computes it). */
	uint32_t Crc32(const void *data, size_t size, uint32_t crc = 0);

	/**
	 * @brief A new, empty project with an identity and timestamps.
	 * @param name Project name (also the default scenery pack name).
	 */
	SceneryProject MakeNewProject(std::string name, ProjectKind kind = ProjectKind::Scenery);

	/**
	 * @brief Repairs what a hand-edited or merged file can get wrong, so the rest of the editor can rely on it:
	 * items, terrain areas and terrain layers without an id (or repeating one) get a fresh id, Airport items whose
	 * airport is missing are dropped, airports no item places are added at the top level, libraries get missing short
	 * ids. Nothing else is filled in, so opening and saving an untouched project writes the same bytes.
	 * @return What was changed (empty when the project was already consistent).
	 */
	std::vector<std::string> NormalizeProject(SceneryProject &project);

	/**
	 * @brief Checks a project for problems X-Plane or the exporters would trip on: coordinates out of range, shapes
	 * with too few nodes, items without a resource, unknown library references, duplicate ids, terrain areas whose
	 * outline or heights can't be used, every airport's apt.dat problems (XPlane::ValidateAptAirport) and its sign kits
	 * (see the overload taking ProjectSignKits). It runs after every edit, so it stays cheap. The kits are
	 * read from their folders relative to @p projectFolder (LoadProjectSignKits, only when the project lists kits);
	 * "" reads none, as for a project that has no folder yet. A project that lists no sign kits gets the same findings
	 * whatever the folder.
	 */
	std::vector<std::string> ValidateProject(const SceneryProject &project,
		const std::filesystem::path &projectFolder = {});

	/**
	 * @brief Where the project's local frame is centered: the datum when set, else the first airport's datum, else the
	 * middle of everything placed. False for an empty project.
	 */
	bool GetProjectCenter(const SceneryProject &project, double &latitude, double &longitude);

	/** @brief Bounding box of every coordinate in the project (airports, items and terrain areas). False when there is none. */
	bool GetProjectBounds(const SceneryProject &project, double &south, double &west, double &north, double &east);

	/* @brief Library virtual paths and pack-relative files the items use, sorted and unique. */
	std::vector<std::string> CollectResources(const SceneryProject &project);

	// -------------------------------------------------------
	// Sign kits

	/**
	 * @brief The id of the sign kit a sign is drawn with: its own kit, else its airport's default. "" for X-Plane's own
	 * row-20 sign: a sign whose kit is XPlane::XPLANE_SIGN_KIT_ID (in any case, whatever the airport's default), or
	 * whose airport's default is X-Plane's. Whether the project lists the kit (SceneryProject::signKits) isn't checked.
	 * XPlane::ResolveSignKit with the airport's defaultSignKit (what the viewport draws signs with).
	 */
	std::string ResolveSignKitId(const XPlane::AptSign &sign, const ProjectAirport &airport);

	/* @brief Where a scenery pack export puts the objects of signs drawn with sign kits: <this>/<kit id>. */
	inline constexpr const char *SIGN_KIT_OBJECTS_FOLDER = "objects/signs";

	/* @brief Why the project's signs can't use one of its kits (ProjectSignKit::problem says it in words). */
	enum class SignKitIssue : uint8_t
	{
		None,
		XPlaneId,							// Its id is XPlane::XPLANE_SIGN_KIT_ID (any case): X-Plane's own signs
		BadId,								// Its id can't name a folder (VFS::CheckPortableName)
		NoProjectFolder,					// The project has no folder yet, which kit folders are relative to
		Unreadable							// XPlane::LoadSignKit failed (ProjectSignKit::errors)
	};

	/* @brief One kit of the project's list, as LoadProjectSignKits read it. */
	struct ProjectSignKit
	{
		SignKitReference reference;			// The entry signs use: the last of the list with this id
		size_t listed = 0;					// Entries of the list with this id (more than 1: listed twice)
		std::filesystem::path folder;		// (project folder / reference.folder), normal; "" without a project folder
		std::shared_ptr<const XPlane::SignKit> kit;	// Null when the project's signs can't use it
		XPlane::SignParseOptions parse;		// Accepts the kit's own glyph names
		SignKitIssue issue = SignKitIssue::None;
		std::string problem;				// Why they can't, as the export words it: "kit 'x' could not be read ..."
		std::vector<std::string> errors;	// XPlane::LoadSignKit's, when it couldn't be read
		bool outsideProject = false;		// Its folder isn't inside the project folder (it is still used)
	};

	/* @brief Why a sign can't be drawn or exported with its kit (ProjectSignKits::CheckSign). */
	enum class KitSignFault : uint8_t
	{
		None,								// It can: drawn and exported as the kit's merged object
		NotListed,							// The project lists no kit with that id (letter case counts)
		KitUnusable,						// The kit can't be used (ProjectSignKit::problem)
		Text,								// Its text, read with the kit's glyph names, has errors or no glyphs
		Layout,								// The kit can't show it (XPlane::LayoutKitSign's first error)
		Merge								// Its pieces don't merge into one object, or that can't be written
	};

	/* @brief ProjectSignKits::CheckSign's verdict on a sign. */
	struct KitSignCheck
	{
		KitSignFault fault = KitSignFault::None;
		std::string problem;				// As the export and the viewport word it; "" for None

		bool operator==(const KitSignCheck &) const = default;
	};

	/**
	 * @brief A project's sign kits, each read once (LoadProjectSignKits), for whatever draws, exports or checks its
	 * kit signs: the editor gives GetUsableKits() to the viewport, ExportSceneryPack places the signs CheckSign
	 * passes (as X-Plane's own row-20 signs otherwise), and ValidateProject reports the others, so all three agree on
	 * the kit a sign is drawn with (ResolveSignKitId) and whether it can be. Keeps what CheckSign read (the kits'
	 * pieces, each distinct sign's verdict) until it is read again. Not thread safe.
	 */
	struct ProjectSignKits
	{
		std::filesystem::path projectFolder;	// The kit folders are relative to it ("": none could be read)
		std::map<std::string, ProjectSignKit, std::less<>> kits;	// By id as signs name them (letter case counts)
		XPlane::SignKitPieceCache pieces;		// The kits' pieces, read once (CheckSign; the export merges with it)
		std::map<std::string, KitSignCheck> checked;	// CheckSign's verdicts by kit, size, padding and text

		/* @brief The kit the project lists with this id (exactly), usable or not; nullptr when there is none. */
		[[nodiscard]] const ProjectSignKit *Find(std::string_view id) const;

		/* @brief The kits signs can use, by id: what the viewport draws them with (SceneAirports::SignKitSet). */
		[[nodiscard]] std::map<std::string, std::shared_ptr<const XPlane::SignKit>> GetUsableKits() const;

		/**
		 * @brief Whether a sign can be drawn and exported with a kit (kitId: ResolveSignKitId, not ""): the project
		 * lists it and it can be used, the sign's text reads with the kit's glyph names, the kit lays it out at its
		 * size and padding (the sign's, else the kit's shorterFace) and the pieces merge into one object WriteObj8
		 * writes, as the export makes it. Signs showing the same glyphs at the same size and padding are checked once.
		 * Never throws.
		 */
		KitSignCheck CheckSign(const XPlane::AptSign &sign, const std::string &kitId);
	};

	/**
	 * @brief Reads the sign kits a project lists (SceneryProject::signKits), each id once: the last entry with an id
	 * is the one signs use, and the only one read. A kit can't be used (ProjectSignKit::issue) when its id is
	 * XPlane::XPLANE_SIGN_KIT_ID or can't name a folder (the export's SIGN_KIT_OBJECTS_FOLDER/<id>), the project has
	 * no folder (projectFolder ""), or XPlane::LoadSignKit fails in (projectFolder / folder). A kit whose signkit.json
	 * gives another id is used (ValidateProject says so); so is one linked from outside the project folder (a relative
	 * folder climbing out of it, or an absolute one: ProjectSignKit::outsideProject), the usual way to share a kit.
	 * Reads nothing for a project that lists no kits. Never throws.
	 */
	ProjectSignKits LoadProjectSignKits(const SceneryProject &project, const std::filesystem::path &projectFolder);

	/**
	 * @brief Reads one of the kits again from its folder (its files changed) as LoadProjectSignKits read it, for the
	 * list it was read from: the other kits stay as they are (the same objects, with what CheckSign kept for them), and
	 * this one's pieces and its signs' verdicts are forgotten. False, changing nothing, when no kit has the id. Never
	 * throws.
	 */
	bool ReloadProjectSignKit(ProjectSignKits &kits, std::string_view id);

	/* @brief Where "Copy into project" puts an imported kit: <project folder>/<this>/<kit id>. */
	inline constexpr const char *SIGN_KIT_COPY_FOLDER = "sign kits";

	/**
	 * @brief How a project names a kit folder (SignKitReference::folder): relative to the project folder, '/'
	 * separated ("../Shared kits/aep", "sign kits/aep"), or the absolute path, '/' separated, when there is no relative
	 * one (another drive on Windows). LoadProjectSignKits reads both. "" for an empty kit folder.
	 */
	std::string MakeSignKitFolderReference(const std::filesystem::path &kitFolder,
		const std::filesystem::path &projectFolder);

	/* @brief Why a kit folder can't be imported into a project (besides the kit's own errors). */
	enum class SignKitImportIssue : uint8_t
	{
		NoProjectFolder,					// The project has no folder yet: save it first
		BadId,								// Its id can't name a folder (SignKitImport::badIdReason)
		Listed,								// The project lists this id already (listedFolder): reload it
		ListedOtherCase,					// The project lists an id only letter case tells apart (listedId)
		CopyExists,							// "Copy into project": its target folder exists
		CopyIntoItself						// "Copy into project": the project folder is inside the kit's folder
	};

	/* @brief What importing a kit folder into a project would do (CheckSignKitImport). */
	struct SignKitImport
	{
		std::filesystem::path folder;		// The kit folder, absolute and normal
		std::optional<XPlane::SignKit> kit;	// As XPlane::LoadSignKit read it; empty when it doesn't load
		std::vector<std::string> kitErrors;	// XPlane::LoadSignKit's, when it doesn't
		std::vector<SignKitImportIssue> issues;	// Why the project can't take it, in the order found
		std::string badIdReason;			// BadId: VFS::CheckPortableName's words
		std::string listedId;				// Listed / ListedOtherCase: the id the project lists ...
		std::string listedFolder;			// ... and its folder
		bool insideProject = false;			// The folder is in the project folder: linked, never copied
		SignKitReference reference;			// What the project lists: the kit where it is, or its copy
		std::filesystem::path copyTo;		// "Copy into project": <project>/SIGN_KIT_COPY_FOLDER/<id>; "" links it

		/* @brief The kit loads and the project can take it. */
		[[nodiscard]] bool CanImport() const { return kit.has_value() && issues.empty(); }

		/* @brief Every reason it can't be imported, in English (the log and tests; the editor words them itself). */
		[[nodiscard]] std::vector<std::string> Describe() const;
	};

	/**
	 * @brief Reads a kit folder (XPlane::LoadSignKit) and works out how the project would list it: linked where it is
	 * (MakeSignKitFolderReference), or, with @p copy, copied into <projectFolder>/SIGN_KIT_COPY_FOLDER/<id> and that
	 * copy listed ("sign kits/<id>"). A kit already inside the project folder is linked whatever @p copy says. It can't
	 * be imported without a project folder, with an id that can't name a folder, an id the project lists (exactly or
	 * but for letter case), or a copy whose folder exists or would land inside the kit itself. Changes nothing on disk
	 * or in the project. Never throws.
	 */
	SignKitImport CheckSignKitImport(const SceneryProject &project, const std::filesystem::path &projectFolder,
		const std::filesystem::path &kitFolder, bool copy);

	/* @brief How far CopySignKitFolder has got (read from another thread), and a way to stop it. */
	struct SignKitCopyProgress
	{
		std::atomic<uint64_t> files{ 0 };			// Files copied ...
		std::atomic<uint64_t> totalFiles{ 0 };		// ... of these (known once the folder is listed)
		std::atomic<uint64_t> bytes{ 0 };
		std::atomic<uint64_t> totalBytes{ 0 };
		std::atomic<bool> cancel{ false };			// Set to stop: the copy is removed
	};

	/**
	 * @brief Copies a kit folder, everything in it, to @p to, which must not exist yet: into a hidden sibling folder
	 * first, renamed to @p to once every file is there, so a copy that fails or is cancelled leaves nothing behind.
	 * Refuses a target inside @p from. Safe to run on a worker thread. Never throws.
	 * @return False (and *error) when it failed or was cancelled.
	 */
	bool CopySignKitFolder(const std::filesystem::path &from, const std::filesystem::path &to,
		SignKitCopyProgress *progress = nullptr, std::string *error = nullptr);

	/**
	 * @brief ValidateProject with the project's kits read before (the editor keeps them, and CheckSign's verdicts,
	 * between runs; @p signKits must have been read from this project's list). Sign kit findings, besides the rest:
	 *  - per airport: a default kit or signs naming a kit the project doesn't list; kit signs the kit can't show or
	 *    whose pieces don't merge (CheckSign), which the export writes as X-Plane's own signs; signs grouped by cause,
	 *    named as the editor names them ("Sign 3 ({@Y}A)", from 1);
	 *  - per kit of the list: listed twice, ids only letter case tells apart, an id of X-Plane's or that can't name a
	 *    folder, a folder missing or a signkit.json that doesn't load (its first errors), a manifest id other than the
	 *    project's. A kit linked from outside the project folder is no finding (the PROJECT panel's SIGN KITS says so).
	 * Kit signs CheckSign passes have their text checked as the kit's (XPlane::AptValidationOptions::kitSigns); every
	 * other sign's text as X-Plane's row-20 text, since that is what the export writes. Never throws.
	 */
	std::vector<std::string> ValidateProject(const SceneryProject &project, ProjectSignKits &signKits);

	// -------------------------------------------------------
	// Road networks

	/* @brief The roads that start or end at a road node (by id), with whether it is their start. */
	std::vector<std::pair<SceneryItem *, bool>> FindRoadsAt(SceneryProject &project, std::string_view nodeId);

	/**
	 * @brief Puts each road's first and last node on the road nodes it names (their positions win), keeping the
	 * handles' offsets. A road whose ends already sit there is left alone.
	 * @return Ids of the roads that moved.
	 */
	std::vector<std::string> SnapRoadEnds(SceneryProject &project);
}

// -------------------------------------------------------
