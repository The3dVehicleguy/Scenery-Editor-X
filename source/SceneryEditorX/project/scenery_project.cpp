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
 * scenery_project.cpp
 * -------------------------------------------------------
 * Created: 18/10/2026
 * -------------------------------------------------------
 */
#include "scenery_project.h"
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/xplane/xp_obj8_writer.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <ctime>
#include <map>
#include <random>
#include <set>
#include <unordered_set>

// -------------------------------------------------------

namespace SceneryEditorX::ProjectFile
{
	namespace
	{
		constexpr char HEX[] = "0123456789abcdef";

		std::mt19937_64 &GetRandom()
		{
			// Seeded once from the OS and the clock: ids made in the same process must never repeat.
			thread_local std::mt19937_64 random([]
			{
				std::random_device device;
				const uint64_t clock = static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
				std::seed_seq seed{ device(), device(), device(), device(), static_cast<uint32_t>(clock), static_cast<uint32_t>(clock >> 32) };
				return std::mt19937_64(seed);
			}());
			return random;
		}

		void AppendHex(std::string &out, uint64_t value, const int digits)
		{
			for (int i = digits - 1; i >= 0; --i)
				out.push_back(HEX[(value >> (i * 4)) & 0xF]);
		}

		bool ValidLatitude(const double value) { return std::isfinite(value) && value >= -90.0 && value <= 90.0; }
		bool ValidLongitude(const double value) { return std::isfinite(value) && value >= -180.0 && value <= 180.0; }

		/* @brief Minimum nodes the outline of a kind needs (0 = no nodes). */
		size_t MinimumNodes(const ItemKind kind)
		{
			switch (kind)
			{
				case ItemKind::Polygon:
				case ItemKind::Orthophoto:
				case ItemKind::ExclusionPolygon:
				case ItemKind::Facade:
					return 3;
				case ItemKind::Line:
				case ItemKind::String:
				case ItemKind::Autogen:
				case ItemKind::ExclusionZone:
				case ItemKind::Road:
					return 2;
				case ItemKind::Forest:
					return 1;
				default:
					return 0;
			}
		}

		template<typename Item, typename Visitor>
		bool Walk(std::vector<Item> &items, const Visitor &visitor, const int depth)
		{
			for (Item &item : items)
			{
				if (!visitor(item, depth))
					return false;
				if (!Walk(item.children, visitor, depth + 1))
					return false;
			}
			return true;
		}

		template<typename Item>
		Item *Find(std::vector<Item> &items, const std::string_view id)
		{
			for (Item &item : items)
			{
				if (item.id == id)
					return &item;
				if (Item *found = Find(item.children, id))
					return found;
			}
			return nullptr;
		}

		std::vector<SceneryItem> *FindList(std::vector<SceneryItem> &items, const std::string_view id, size_t *index)
		{
			for (size_t i = 0; i < items.size(); ++i)
			{
				if (items[i].id == id)
				{
					if (index)
						*index = i;
					return &items;
				}
				if (std::vector<SceneryItem> *found = FindList(items[i].children, id, index))
					return found;
			}
			return nullptr;
		}

		void Extend(double &south, double &west, double &north, double &east, bool &any, const double latitude, const double longitude)
		{
			if (!ValidLatitude(latitude) || !ValidLongitude(longitude))
				return;
			if (!any)
			{
				south = north = latitude;
				west = east = longitude;
				any = true;
				return;
			}
			south = std::min(south, latitude);
			north = std::max(north, latitude);
			west = std::min(west, longitude);
			east = std::max(east, longitude);
		}
	}

	// -------------------------------------------------------

	const char *GetProjectKindName(const ProjectKind kind)
	{
		switch (kind)
		{
			case ProjectKind::Scenery:	return "scenery";
			case ProjectKind::Library:	return "library";
		}
		return "scenery";
	}

	const std::vector<std::pair<uint32_t, const char *>> &GetExclusionNames()
	{
		static const std::vector<std::pair<uint32_t, const char *>> names =
		{
			{ ExcludeObjects, "objects" }, { ExcludeFacades, "facades" }, { ExcludeForests, "forests" }, { ExcludeBeaches, "beaches" },
			{ ExcludeRoads, "roads" }, { ExcludeLines, "lines" }, { ExcludePolygons, "polygons" }, { ExcludeStrings, "strings" }
		};
		return names;
	}

	const char *GetItemKindName(const ItemKind kind)
	{
		switch (kind)
		{
			case ItemKind::Group:				return "group";
			case ItemKind::Airport:				return "airport";
			case ItemKind::Object:				return "object";
			case ItemKind::Polygon:				return "polygon";
			case ItemKind::Orthophoto:			return "orthophoto";
			case ItemKind::Line:				return "line";
			case ItemKind::String:				return "string";
			case ItemKind::Forest:				return "forest";
			case ItemKind::Facade:				return "facade";
			case ItemKind::Autogen:				return "autogen";
			case ItemKind::ExclusionZone:		return "exclusion-zone";
			case ItemKind::ExclusionPolygon:	return "exclusion-polygon";
			case ItemKind::Raw:					return "wed-raw";
			case ItemKind::RoadNode:			return "road-node";
			case ItemKind::Road:				return "road";
		}
		return "object";
	}

	bool HasResource(const ItemKind kind)
	{
		switch (kind)
		{
			case ItemKind::Object:
			case ItemKind::Polygon:
			case ItemKind::Orthophoto:
			case ItemKind::Line:
			case ItemKind::String:
			case ItemKind::Forest:
			case ItemKind::Facade:
			case ItemKind::Autogen:
			case ItemKind::Road:
				return true;
			default:
				return false;
		}
	}

	bool HasNodes(const ItemKind kind)
	{
		return MinimumNodes(kind) > 0;
	}

	// -------------------------------------------------------

	ProjectAirport *SceneryProject::FindAirport(const std::string_view id)
	{
		const auto it = std::ranges::find_if(airports, [id](const ProjectAirport &airport) { return airport.airport.id == id; });
		return it != airports.end() ? &*it : nullptr;
	}

	const ProjectAirport *SceneryProject::FindAirport(const std::string_view id) const
	{
		return const_cast<SceneryProject *>(this)->FindAirport(id);
	}

	SceneryItem *SceneryProject::FindItem(const std::string_view id)
	{
		return id.empty() ? nullptr : Find(items, id);
	}

	const SceneryItem *SceneryProject::FindItem(const std::string_view id) const
	{
		return const_cast<SceneryProject *>(this)->FindItem(id);
	}

	std::vector<SceneryItem> *SceneryProject::FindParentList(const std::string_view id, size_t *index)
	{
		return id.empty() ? nullptr : FindList(items, id, index);
	}

	void SceneryProject::ForEachItem(const std::function<bool(SceneryItem &item, int depth)> &visitor)
	{
		Walk(items, visitor, 0);
	}

	void SceneryProject::ForEachItem(const std::function<bool(const SceneryItem &item, int depth)> &visitor) const
	{
		Walk(const_cast<std::vector<SceneryItem> &>(items), [&visitor](SceneryItem &item, const int depth) { return visitor(item, depth); }, 0);
	}

	size_t SceneryProject::CountItems() const
	{
		size_t count = 0;
		ForEachItem([&count](const SceneryItem &, int) { ++count; return true; });
		return count;
	}

	size_t SceneryProject::CountItems(const ItemKind kind) const
	{
		size_t count = 0;
		ForEachItem([&count, kind](const SceneryItem &item, int) { count += item.kind == kind; return true; });
		return count;
	}

	const LibraryReference *SceneryProject::FindLibrary(const std::string_view shortId) const
	{
		const auto it = std::ranges::find_if(libraries, [shortId](const LibraryReference &library) { return library.shortId == shortId; });
		return it != libraries.end() ? &*it : nullptr;
	}

	TerrainEditArea *SceneryProject::FindTerrainArea(const std::string_view id)
	{
		const auto it = std::ranges::find(terrainAreas, id, &TerrainEditArea::id);
		return it != terrainAreas.end() ? &*it : nullptr;
	}

	const TerrainEditArea *SceneryProject::FindTerrainArea(const std::string_view id) const
	{
		return const_cast<SceneryProject *>(this)->FindTerrainArea(id);
	}

	TerrainLayer *TerrainEditArea::FindLayer(const std::string_view layerId)
	{
		const auto it = std::ranges::find(layers, layerId, &TerrainLayer::id);
		return it != layers.end() ? &*it : nullptr;
	}

	const TerrainLayer *TerrainEditArea::FindLayer(const std::string_view layerId) const
	{
		return const_cast<TerrainEditArea *>(this)->FindLayer(layerId);
	}

	// -------------------------------------------------------

	std::string MakeItemId()
	{
		std::string id;
		id.reserve(12);
		AppendHex(id, GetRandom()() & 0xFFFFFFFFFFFFull, 12);
		return id;
	}

	std::string MakeUuid()
	{
		uint64_t high = GetRandom()();
		uint64_t low = GetRandom()();
		high = (high & 0xFFFFFFFFFFFF0FFFull) | 0x0000000000004000ull;		// Version 4
		low = (low & 0x3FFFFFFFFFFFFFFFull) | 0x8000000000000000ull;		// Variant 10xx

		std::string uuid;
		uuid.reserve(36);
		AppendHex(uuid, high >> 32, 8);
		uuid.push_back('-');
		AppendHex(uuid, (high >> 16) & 0xFFFF, 4);
		uuid.push_back('-');
		AppendHex(uuid, high & 0xFFFF, 4);
		uuid.push_back('-');
		AppendHex(uuid, low >> 48, 4);
		uuid.push_back('-');
		AppendHex(uuid, low & 0xFFFFFFFFFFFFull, 12);
		return uuid;
	}

	std::string MakeLibraryShortId(const std::string_view libraryName)
	{
		uint32_t hash = 2166136261u;
		for (const char c : libraryName)
		{
			hash ^= static_cast<uint8_t>(c);
			hash *= 16777619u;
		}
		std::string id;
		AppendHex(id, hash, 8);
		return id;
	}

	std::string GetUtcTimestamp()
	{
		const std::time_t now = std::time(nullptr);
		std::tm utc{};
#if defined(_WIN32)
		gmtime_s(&utc, &now);
#else
		gmtime_r(&now, &utc);
#endif
		char text[32];
		std::strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%SZ", &utc);
		return text;
	}

	uint64_t HashFnv1a64(const std::string_view bytes, uint64_t seed)
	{
		for (const char c : bytes)
		{
			seed ^= static_cast<uint8_t>(c);
			seed *= 0x100000001b3ull;
		}
		return seed;
	}

	uint32_t Crc32(const void *data, const size_t size, uint32_t crc)
	{
		static const std::array<uint32_t, 256> table = []
		{
			std::array<uint32_t, 256> values{};
			for (uint32_t i = 0; i < 256; ++i)
			{
				uint32_t c = i;
				for (int k = 0; k < 8; ++k)
					c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
				values[i] = c;
			}
			return values;
		}();

		const auto *bytes = static_cast<const uint8_t *>(data);
		crc = ~crc;
		for (size_t i = 0; i < size; ++i)
			crc = table[(crc ^ bytes[i]) & 0xFF] ^ (crc >> 8);
		return ~crc;
	}

	// -------------------------------------------------------

	SceneryProject MakeNewProject(std::string name, const ProjectKind kind)
	{
		SceneryProject project;
		project.info.name = std::move(name);
		project.info.uuid = MakeUuid();
		project.info.kind = kind;
		project.info.created = GetUtcTimestamp();
		project.info.modified = project.info.created;
		project.info.packageName = project.info.name;
		if (kind == ProjectKind::Library)
		{
			project.library.emplace();
			project.library->version = 800;
		}
		return project;
	}

	std::vector<std::string> NormalizeProject(SceneryProject &project)
	{
		std::vector<std::string> changes;

		// Unique item ids (a merge can bring two items with the same id: the second one gets a new id)
		std::unordered_set<std::string> ids;
		project.ForEachItem([&](SceneryItem &item, int)
		{
			if (item.id.empty() || ids.contains(item.id))
			{
				const std::string old = item.id;
				do
					item.id = MakeItemId();
				while (ids.contains(item.id));
				changes.push_back(old.empty() ? "Item '" + item.name + "' had no id; it is now " + item.id
											  : "Item id " + old + " was used twice; the second '" + item.name + "' is now " + item.id);
			}
			ids.insert(item.id);
			return true;
		});

		// Airport items must name an airport of the project
		std::set<std::string> placed;
		const std::function<void(std::vector<SceneryItem> &)> prune = [&](std::vector<SceneryItem> &items)
		{
			for (size_t i = 0; i < items.size();)
			{
				SceneryItem &item = items[i];
				if (item.kind == ItemKind::Airport && (!project.FindAirport(item.airportId) || placed.contains(item.airportId)))
				{
					changes.push_back(project.FindAirport(item.airportId) ? "Airport " + item.airportId + " was placed twice; the second placement was removed"
																		  : "Airport item " + item.id + " names a missing airport '" + item.airportId + "'; its children moved up");
					std::vector<SceneryItem> children = std::move(item.children);
					items.erase(items.begin() + static_cast<std::ptrdiff_t>(i));
					items.insert(items.begin() + static_cast<std::ptrdiff_t>(i), std::make_move_iterator(children.begin()), std::make_move_iterator(children.end()));
					continue;
				}
				if (item.kind == ItemKind::Airport)
					placed.insert(item.airportId);
				if (!item.IsContainer() && !item.children.empty())
				{
					changes.push_back("Item " + item.id + " (" + GetItemKindName(item.kind) + ") can't hold children; they moved up");
					std::vector<SceneryItem> children = std::move(item.children);
					item.children.clear();
					// Inserting reallocates `items` (and `item`): the children are visited as siblings next.
					items.insert(items.begin() + static_cast<std::ptrdiff_t>(i) + 1, std::make_move_iterator(children.begin()), std::make_move_iterator(children.end()));
					++i;
					continue;
				}
				prune(item.children);
				++i;
			}
		};
		prune(project.items);

		// Airport ids must be unique too (the items reference them)
		std::set<std::string> airportIds;
		for (ProjectAirport &airport : project.airports)
		{
			if (airport.airport.id.empty())
			{
				airport.airport.id = "XXXX";
				changes.push_back("An airport had no id; it is now XXXX");
			}
			if (airportIds.contains(airport.airport.id))
			{
				const std::string old = airport.airport.id;
				int suffix = 2;
				while (airportIds.contains(old + std::to_string(suffix)))
					++suffix;
				airport.airport.id = old + std::to_string(suffix);
				changes.push_back("Airport id " + old + " was used twice; the second is now " + airport.airport.id);
			}
			airportIds.insert(airport.airport.id);
			if (!placed.contains(airport.airport.id))
			{
				SceneryItem item;
				item.kind = ItemKind::Airport;
				item.id = MakeItemId();
				while (ids.contains(item.id))
					item.id = MakeItemId();
				ids.insert(item.id);
				item.name = airport.airport.name;
				item.airportId = airport.airport.id;
				project.items.push_back(std::move(item));
				placed.insert(airport.airport.id);
				changes.push_back("Airport " + airport.airport.id + " was not in the hierarchy; it was added at the top level");
			}
		}

		for (LibraryReference &library : project.libraries)
		{
			if (library.shortId.empty())
			{
				library.shortId = MakeLibraryShortId(library.name.empty() ? library.localPath : library.name);
				changes.push_back("Library '" + library.name + "' got the short id " + library.shortId);
			}
		}

		// Terrain areas and layers are found by their ids; a layer's is unique among those of every area
		std::unordered_set<std::string> areaIds, layerIds;
		const auto makeUnique = [&changes](std::unordered_set<std::string> &used, std::string &id, const std::string &name, const char *what)
		{
			if (id.empty() || used.contains(id))
			{
				const std::string old = id;
				do
					id = MakeItemId();
				while (used.contains(id));
				changes.push_back(old.empty() ? std::string(what) + " '" + name + "' had no id; it is now " + id
											  : std::string(what) + " id " + old + " was used twice; the second '" + name + "' is now " + id);
			}
			used.insert(id);
		};
		for (TerrainEditArea &area : project.terrainAreas)
		{
			makeUnique(areaIds, area.id, area.name, "Terrain area");
			for (TerrainLayer &layer : area.layers)
				makeUnique(layerIds, layer.id, layer.name, "Terrain layer");
		}

		if (project.info.uuid.empty())
		{
			project.info.uuid = MakeUuid();
			changes.push_back("The project had no uuid; it got " + project.info.uuid);
		}
		if (project.info.kind == ProjectKind::Library && !project.library)
		{
			project.library.emplace();
			project.library->version = 800;
		}
		return changes;
	}

	namespace
	{
		std::string LowerAscii(std::string text)
		{
			for (char &c : text)
			{
				if (c >= 'A' && c <= 'Z')
					c = static_cast<char>(c - 'A' + 'a');
			}
			return text;
		}

		/* @brief Signs as the editor names them (from 1): "Sign 3 ({@Y}A)", "Sign 3 ({@Y}A) and 2 more signs". */
		std::string NameSigns(const XPlane::AptAirport &airport, const std::vector<size_t> &signs)
		{
			const size_t first = signs.front();
			std::string name = "Sign " + std::to_string(first + 1) + " (" + airport.signs[first].text + ")";
			if (signs.size() == 2)
				name += " and 1 more sign";
			else if (signs.size() > 2)
				name += " and " + std::to_string(signs.size() - 1) + " more signs";
			return name;
		}

		/* @brief " (it lists 'Test-Kit': letter case counts)" when the project lists the id in another case. */
		std::string CaseHint(const ProjectSignKits &signKits, const std::string &id)
		{
			const std::string lower = LowerAscii(id);
			for (const auto &[listed, kit] : signKits.kits)
			{
				if (listed != id && LowerAscii(listed) == lower)
					return " (it lists '" + listed + "': letter case counts)";
			}
			return {};
		}

		/* @brief "a, b and c". */
		std::string JoinNames(const std::vector<std::string> &names)
		{
			std::string joined;
			for (size_t i = 0; i < names.size(); ++i)
			{
				if (i > 0)
					joined += i + 1 == names.size() ? " and " : ", ";
				joined += "'" + names[i] + "'";
			}
			return joined;
		}

		/**
		 * @brief The kit signs of an airport (ResolveSignKitId): those CheckSign passes are added to @p passed (their
		 * text is the kit's), the signs each kit id draws are counted in @p counts, and what keeps the others from
		 * their kit becomes findings, grouped by cause in the order of their first sign. A kit that can't be used is
		 * reported once with the list (CheckSignKitList); signs following a default the project doesn't list, with
		 * the default.
		 */
		void CheckAirportKitSigns(const ProjectAirport &airport, ProjectSignKits &signKits, std::set<size_t> &passed,
			std::map<std::string, size_t> &counts, std::vector<std::string> &problems)
		{
			const std::string &id = airport.airport.id;
			const std::vector<XPlane::AptSign> &signs = airport.airport.signs;
			const std::string defaultKit = XPlane::ResolveSignKit(XPlane::AptSign{}, airport.defaultSignKit);
			size_t followers = 0;		// Signs naming no kit, so following an unlisted default

			struct Group
			{
				KitSignFault fault = KitSignFault::None;
				std::string kitId;
				std::string problem;
				std::vector<size_t> signs;
			};
			std::vector<Group> groups;
			try
			{
				for (size_t i = 0; i < signs.size(); ++i)
				{
					const std::string kitId = ResolveSignKitId(signs[i], airport);
					if (kitId.empty())
						continue;
					++counts[kitId];
					const KitSignCheck check = signKits.CheckSign(signs[i], kitId);
					if (check.fault == KitSignFault::None)
					{
						passed.insert(i);
						continue;
					}
					if (check.fault == KitSignFault::KitUnusable)
						continue;
					if (check.fault == KitSignFault::NotListed && signs[i].kit.empty())
					{
						++followers;
						continue;
					}
					const auto same = std::ranges::find_if(groups, [&](const Group &group)
					{
						return group.fault == check.fault && group.kitId == kitId && group.problem == check.problem;
					});
					if (same != groups.end())
						same->signs.push_back(i);
					else
						groups.push_back({ check.fault, kitId, check.problem, { i } });
				}
			}
			catch (const std::exception &e)
			{
				problems.push_back(id + ": its signs drawn with sign kits could not be checked: " + e.what());
				return;
			}

			if (!defaultKit.empty() && !signKits.Find(defaultKit))
			{
				std::string text = id + ": the airport's default sign kit '" + defaultKit + "' isn't one of the "
					"project's sign kits" + CaseHint(signKits, defaultKit);
				if (followers == 1)
					text += ", so its sign that names no kit is exported as X-Plane's own sign";
				else if (followers > 1)
				{
					text += ", so its " + std::to_string(followers) + " signs that name no kit are exported as "
						"X-Plane's own signs";
				}
				problems.push_back(text + ": add the kit to the project's sign kits or choose another default");
			}

			for (const Group &group : groups)
			{
				const bool one = group.signs.size() == 1;
				const std::string signsName = NameSigns(airport.airport, group.signs);
				const std::string exported = one ? "it is exported as X-Plane's own sign" :
					"they are exported as X-Plane's own signs";
				const std::string its = one ? "its" : "their";
				switch (group.fault)
				{
					case KitSignFault::NotListed:
						problems.push_back(id + ": " + signsName + (one ? " names" : " name") + " the sign kit '" +
							group.kitId + "', which isn't one of the project's sign kits" +
							CaseHint(signKits, group.kitId) + ", so " + exported + ": add the kit to the project's "
							"sign kits or choose another kit");
						break;
					case KitSignFault::Text:
						problems.push_back(id + ": " + signsName + ": " + group.problem + " (read with kit '" +
							group.kitId + "'), so " + exported + " with the same text: correct " + its + " text");
						break;
					case KitSignFault::Layout:
						problems.push_back(id + ": " + signsName + ": " + group.problem + ", so " + exported +
							" with the same text: change " + its + " text or size, or choose another kit");
						break;
					case KitSignFault::Merge:
						problems.push_back(id + ": " + signsName + ": " + group.problem + ", so " + exported +
							" with the same text: fix the kit's pieces");
						break;
					case KitSignFault::None:
					case KitSignFault::KitUnusable:
						break;
				}
			}
		}

		/**
		 * @brief Findings about the project's list of kits, each id once in list order: listed twice, ids only letter
		 * case tells apart, kits that can't be used (with how many signs that sends to X-Plane's own signs: @p counts),
		 * a manifest id other than the project's. A kit linked from outside the project folder is no finding: linking
		 * kits where they are is the usual way (the PROJECT panel's SIGN KITS notes it).
		 */
		void CheckSignKitList(const SceneryProject &project, const ProjectSignKits &signKits,
			const std::map<std::string, size_t> &counts, std::vector<std::string> &problems)
		{
			try
			{
				std::vector<std::string> order;
				std::set<std::string> seen;
				std::map<std::string, std::vector<std::string>> byLowerCase;
				for (const SignKitReference &reference : project.signKits)
				{
					if (!seen.insert(reference.id).second)
						continue;
					order.push_back(reference.id);
					byLowerCase[LowerAscii(reference.id)].push_back(reference.id);
				}

				for (const std::string &id : order)
				{
					const std::string name = "Sign kit '" + id + "'";
					const std::vector<std::string> &cased = byLowerCase[LowerAscii(id)];
					if (cased.size() > 1 && cased.front() == id)
					{
						problems.push_back("Sign kits " + JoinNames(cased) + " differ only in letter case, so a "
							"scenery pack export can't give each its own folder in " + SIGN_KIT_OBJECTS_FOLDER +
							" (Windows and macOS ignore case): the signs of every kit but the first it meets are "
							"written as X-Plane's own signs; give the kits ids that differ in more than letter case");
					}

					const ProjectSignKit *kit = signKits.Find(id);
					if (!kit)
						continue;		// Listed after the kits were read
					if (kit->listed > 1)
					{
						std::string folders;
						for (const SignKitReference &reference : project.signKits)
						{
							if (reference.id == id)
								folders += (folders.empty() ? "" : ", ") + reference.folder;
						}
						problems.push_back(name + " is listed " + std::to_string(kit->listed) + " times (" + folders +
							"): its signs use the last, " + kit->reference.folder + "; remove the others");
					}

					const auto found = counts.find(id);
					const size_t used = found != counts.end() ? found->second : 0;
					const std::string sent = used == 0 ? std::string() : used == 1 ?
						std::string(". Its sign is exported as X-Plane's own sign") :
						". Its " + std::to_string(used) + " signs are exported as X-Plane's own signs";
					const std::string newId =
						": give the kit another id (in its signkit.json and the project's sign kits)";
					switch (kit->issue)
					{
						case SignKitIssue::XPlaneId:
							problems.push_back(name + " (" + kit->reference.folder + "): the id '" + id + "' names "
								"X-Plane's own signs, so no sign can be drawn with this kit" + newId);
							break;
						case SignKitIssue::BadId:
							problems.push_back("Sign " + kit->problem + sent + newId);
							break;
						case SignKitIssue::NoProjectFolder:
							problems.push_back("Sign " + kit->problem + sent);
							break;
						case SignKitIssue::Unreadable:
						{
							std::string text = name + " could not be read from " + VFS::ToUtf8(kit->folder);
							constexpr size_t SHOWN = 3;
							for (size_t i = 0; i < kit->errors.size() && i < SHOWN; ++i)
								text += (i == 0 ? ": " : "; ") + kit->errors[i];
							if (kit->errors.size() > SHOWN)
								text += " (and " + std::to_string(kit->errors.size() - SHOWN) + " more problems)";
							problems.push_back(text + sent + ": fix the kit, or the folder the project names for it (" +
								kit->reference.folder + ")");
							break;
						}
						case SignKitIssue::None:
						{
							if (kit->kit && kit->kit->id != id)
							{
								problems.push_back(name + " (" + kit->reference.folder + "): its signkit.json calls "
									"it '" + kit->kit->id + "', but the project and its signs name it '" + id +
									"': give the two the same id");
							}
							break;
						}
					}
				}
			}
			catch (const std::exception &e)
			{
				problems.push_back(std::string("The project's sign kits could not be checked: ") + e.what());
			}
		}
	}

	std::vector<std::string> ValidateProject(const SceneryProject &project, const std::filesystem::path &projectFolder)
	{
		ProjectSignKits signKits = LoadProjectSignKits(project, projectFolder);
		return ValidateProject(project, signKits);
	}

	std::vector<std::string> ValidateProject(const SceneryProject &project, ProjectSignKits &signKits)
	{
		std::vector<std::string> problems;
		std::unordered_set<std::string> ids;

		project.ForEachItem([&](const SceneryItem &item, int)
		{
			const std::string label = std::string(GetItemKindName(item.kind)) + " '" + (item.name.empty() ? item.id : item.name) + "'";
			if (item.id.empty())
				problems.push_back(label + " has no id");
			else if (!ids.insert(item.id).second)
				problems.push_back(label + " repeats the id " + item.id);

			if (HasResource(item.kind) && item.resource.empty())
				problems.push_back(label + " has no resource");
			if (!item.library.empty() && !project.FindLibrary(item.library))
				problems.push_back(label + " references the unknown library " + item.library);

			if (item.kind == ItemKind::Object)
			{
				if (!ValidLatitude(item.latitude) || !ValidLongitude(item.longitude))
					problems.push_back(label + " has an invalid position");
				if (item.showLevel < 1 || item.showLevel > 6)
					problems.push_back(label + " has show level " + std::to_string(item.showLevel) + " (1..6)");
			}

			if (const size_t minimum = MinimumNodes(item.kind); minimum > 0)
			{
				if (item.rings.empty() || item.rings.front().size() < minimum)
					problems.push_back(label + " needs at least " + std::to_string(minimum) + " nodes");
				if (item.kind == ItemKind::ExclusionZone && !item.rings.empty() && item.rings.front().size() != 2)
					problems.push_back(label + " needs exactly 2 corner nodes");
				for (const GeoRing &ring : item.rings)
				{
					for (const GeoNode &node : ring)
					{
						if (!ValidLatitude(node.latitude) || !ValidLongitude(node.longitude))
						{
							problems.push_back(label + " has a node outside -90..90 / -180..180");
							break;
						}
					}
				}
			}

			if ((item.kind == ItemKind::ExclusionZone || item.kind == ItemKind::ExclusionPolygon) && item.exclusions == 0)
				problems.push_back(label + " excludes nothing");
			if (item.kind == ItemKind::Airport && !project.FindAirport(item.airportId))
				problems.push_back(label + " names the missing airport '" + item.airportId + "'");
			if (item.kind == ItemKind::RoadNode && (!ValidLatitude(item.latitude) || !ValidLongitude(item.longitude)))
				problems.push_back(label + " has an invalid position");
			if (item.kind == ItemKind::Road && (item.roadSubtype < 0 || item.roadSubtype > 255))
				problems.push_back(label + " has road type " + std::to_string(item.roadSubtype) + " (DSF road types are 0..255)");
			return true;
		});

		// Roads run between road nodes, and their ends sit on them
		std::map<std::string, const SceneryItem *, std::less<>> roadNodes;
		project.ForEachItem([&roadNodes](const SceneryItem &item, int)
		{
			if (item.kind == ItemKind::RoadNode)
				roadNodes[item.id] = &item;
			return true;
		});
		project.ForEachItem([&](const SceneryItem &item, int)
		{
			if (item.kind != ItemKind::Road)
				return true;
			const std::string label = "road '" + (item.name.empty() ? item.id : item.name) + "'";
			for (const bool start : { true, false })
			{
				const std::string &id = start ? item.startNode : item.endNode;
				const auto it = roadNodes.find(id);
				if (it == roadNodes.end())
				{
					problems.push_back(label + (start ? " starts" : " ends") + " at the missing road node '" + id + "'");
					continue;
				}
				if (item.rings.empty() || item.rings[0].empty())
					continue;
				const GeoNode &end = start ? item.rings[0].front() : item.rings[0].back();
				if (std::abs(end.latitude - it->second->latitude) > 1e-7 || std::abs(end.longitude - it->second->longitude) > 1e-7)
					problems.push_back(label + (start ? "'s start" : "'s end") + " isn't at its road node");
			}
			if (!item.startNode.empty() && item.startNode == item.endNode && !item.rings.empty() && item.rings[0].size() < 3)
				problems.push_back(label + " starts and ends at one node with nothing between");
			return true;
		});

		std::set<std::string> airportIds;
		std::map<std::string, size_t> kitSigns;		// Signs drawn with each kit id, in every airport
		for (const ProjectAirport &airport : project.airports)
		{
			if (!airportIds.insert(airport.airport.id).second)
				problems.push_back("Airport id " + airport.airport.id + " is used twice");
			// Kit signs the export places as their kit's objects have the kit's text; the rest is row-20 text
			XPlane::AptValidationOptions options;
			std::vector<std::string> kitProblems;
			CheckAirportKitSigns(airport, signKits, options.kitSigns, kitSigns, kitProblems);
			for (const std::string &problem : XPlane::ValidateAptAirport(airport.airport, options))
				problems.push_back(airport.airport.id + ": " + problem);
			problems.insert(problems.end(), kitProblems.begin(), kitProblems.end());
		}
		CheckSignKitList(project, signKits, kitSigns, problems);

		for (const TerrainEditArea &area : project.terrainAreas)
		{
			const std::string label = "terrain area '" + (area.name.empty() ? area.id : area.name) + "'";
			if (area.ring.size() < 3)
				problems.push_back(label + " needs at least 3 points");
			else if (std::ranges::any_of(area.ring, [](const auto &point) { return !ValidLatitude(point.first) || !ValidLongitude(point.second); }))
				problems.push_back(label + " has a point outside -90..90 / -180..180");
			else if (XPlane::IsTerrainRingCrossed(area.ring))
				problems.push_back(label + " has an outline that crosses or touches itself");
			for (const TerrainLayer &layer : area.layers)
			{
				if (const std::string problem = XPlane::CheckTerrainHeights(layer.heights); !problem.empty())
					problems.push_back(label + ", layer '" + (layer.name.empty() ? layer.id : layer.name) + "': " + problem);
			}
		}

		if (project.library)
		{
			std::set<std::string> regions;
			for (const XPlane::LibraryRegion &region : project.library->regions)
				regions.insert(region.name);
			for (const XPlane::LibraryExport &entry : project.library->exports)
			{
				if (entry.virtualPath.empty() || entry.realPath.empty())
					problems.push_back("Library export without a virtual or real path");
				else if (entry.virtualPath.find(' ') != std::string::npos)
					problems.push_back("Library virtual path '" + entry.virtualPath + "' contains a space");
				if (!entry.region.empty() && !regions.contains(entry.region))
					problems.push_back("Library export " + entry.virtualPath + " uses the undefined region " + entry.region);
			}
		}
		return problems;
	}

	bool GetProjectCenter(const SceneryProject &project, double &latitude, double &longitude)
	{
		if (project.datum.valid)
		{
			latitude = project.datum.latitude;
			longitude = project.datum.longitude;
			return true;
		}
		for (const ProjectAirport &airport : project.airports)
		{
			if (airport.airport.GetDatum(latitude, longitude))
				return true;
		}
		double south = 0.0, west = 0.0, north = 0.0, east = 0.0;
		if (!GetProjectBounds(project, south, west, north, east))
			return false;
		latitude = (south + north) * 0.5;
		longitude = (west + east) * 0.5;
		return true;
	}

	bool GetProjectBounds(const SceneryProject &project, double &south, double &west, double &north, double &east)
	{
		bool any = false;
		for (const ProjectAirport &airport : project.airports)
		{
			double s = 0.0, w = 0.0, n = 0.0, e = 0.0;
			if (airport.airport.GetBounds(s, w, n, e))
			{
				Extend(south, west, north, east, any, s, w);
				Extend(south, west, north, east, any, n, e);
			}
		}
		project.ForEachItem([&](const SceneryItem &item, int)
		{
			if (item.kind == ItemKind::Object)
				Extend(south, west, north, east, any, item.latitude, item.longitude);
			for (const GeoRing &ring : item.rings)
			{
				for (const GeoNode &node : ring)
					Extend(south, west, north, east, any, node.latitude, node.longitude);
			}
			return true;
		});
		for (const TerrainEditArea &area : project.terrainAreas)
		{
			for (const auto &[latitude, longitude] : area.ring)
				Extend(south, west, north, east, any, latitude, longitude);
		}
		return any;
	}

	std::vector<std::string> CollectResources(const SceneryProject &project)
	{
		std::set<std::string> resources;
		project.ForEachItem([&resources](const SceneryItem &item, int)
		{
			if (HasResource(item.kind) && !item.resource.empty())
				resources.insert(item.resource);
			return true;
		});
		return { resources.begin(), resources.end() };
	}

	// -------------------------------------------------------
	// Sign kits

	std::string ResolveSignKitId(const XPlane::AptSign &sign, const ProjectAirport &airport)
	{
		return XPlane::ResolveSignKit(sign, airport.defaultSignKit);	// The scene resolves signs the same way
	}

	const ProjectSignKit *ProjectSignKits::Find(const std::string_view id) const
	{
		const auto it = kits.find(id);
		return it != kits.end() ? &it->second : nullptr;
	}

	std::map<std::string, std::shared_ptr<const XPlane::SignKit>> ProjectSignKits::GetUsableKits() const
	{
		std::map<std::string, std::shared_ptr<const XPlane::SignKit>> usable;
		for (const auto &[id, entry] : kits)
		{
			if (entry.kit)
				usable.emplace(id, entry.kit);
		}
		return usable;
	}

	KitSignCheck ProjectSignKits::CheckSign(const XPlane::AptSign &sign, const std::string &kitId)
	{
		const ProjectSignKit *entry = Find(kitId);
		if (!entry)
			return { KitSignFault::NotListed, "kit '" + kitId + "' isn't one of the project's sign kits" };
		if (!entry->kit)
			return { KitSignFault::KitUnusable, entry->problem };
		const XPlane::SignKit &kit = *entry->kit;

		// The export's and the viewport's words, and the export's key: one verdict per distinct sign
		const XPlane::SignText text = XPlane::ParseSignText(sign.text, entry->parse);
		if (!text.IsValid())
		{
			return { KitSignFault::Text, text.errors.empty() ? std::string("the sign has no glyphs") :
				"the sign text has errors: " + text.errors.front().message };
		}
		XPlane::SignKitLayoutOptions options;
		options.shorterFace = XPlane::GetSignKitLayoutOptions(sign).shorterFace.value_or(kit.shorterFace);
		const std::string key = kitId + '\n' + std::to_string(sign.size) + '\n' +
			(*options.shorterFace == XPlane::SignKitPadSide::Start ? "start" : "end") + '\n' +
			XPlane::WriteSignText(text);
		if (const auto known = checked.find(key); known != checked.end())
			return known->second;

		KitSignCheck verdict;
		try
		{
			const XPlane::SignKitLayout layout = XPlane::LayoutKitSign(kit, text, sign.size, options);
			XPlane::Obj8Data object;
			std::string error, obj;
			if (!layout.errors.empty())
				verdict = { KitSignFault::Layout, XPlane::DescribeKitLayoutError(kitId, layout.errors.front()) };
			else if (!XPlane::BuildKitSignObject(kit, layout, pieces, object, &error))
				verdict = { KitSignFault::Merge, XPlane::DescribeKitMergeError(kitId, error) };
			else if (!XPlane::WriteObj8(object, obj, &error))
				verdict = { KitSignFault::Merge, "kit '" + kitId + "': the merged sign can't be written: " + error };
		}
		catch (const std::exception &e)
		{
			verdict = { KitSignFault::Merge, "kit '" + kitId + "': the sign can't be built: " + e.what() };
		}
		checked.emplace(key, verdict);
		return verdict;
	}

	namespace
	{
		/* @brief Reads one kit of the project's list (reference and listed count set), as LoadProjectSignKits does. */
		void ReadProjectSignKit(const std::string &id, ProjectSignKit &entry,
			const std::filesystem::path &projectFolder)
		{
			try
			{
				if (XPlane::IsXPlaneSignKitId(id))
				{
					entry.issue = SignKitIssue::XPlaneId;
					entry.problem = "kit '" + id + "' can't be used: '" + id + "' names X-Plane's own signs";
					return;
				}
				if (const std::string why = VFS::CheckPortableName(id); !why.empty())
				{
					entry.issue = SignKitIssue::BadId;
					entry.problem = "kit '" + id + "' can't name a folder in " + SIGN_KIT_OBJECTS_FOLDER + ": " + why;
					return;
				}
				if (projectFolder.empty())
				{
					entry.issue = SignKitIssue::NoProjectFolder;
					entry.problem = "kit '" + id + "' can't be read: the project has no folder yet (save it first)";
					return;
				}
				entry.folder = (projectFolder / VFS::FromUtf8(entry.reference.folder)).lexically_normal();
				entry.outsideProject = !VFS::IsInside(entry.folder, projectFolder);
				XPlane::SignKitLoadResult result = XPlane::LoadSignKit(entry.folder);
				if (!result.kit)
				{
					entry.issue = SignKitIssue::Unreadable;
					entry.problem = "kit '" + id + "' could not be read from " + VFS::ToUtf8(entry.folder);
					if (!result.errors.empty())
						entry.problem += ": " + result.errors.front();
					if (result.errors.size() > 1)
						entry.problem += " (and " + std::to_string(result.errors.size() - 1) + " more problems)";
					entry.errors = std::move(result.errors);
					return;
				}
				entry.parse = result.kit->GetParseOptions();
				entry.kit = std::make_shared<const XPlane::SignKit>(std::move(*result.kit));
			}
			catch (const std::exception &e)
			{
				entry.issue = SignKitIssue::Unreadable;
				entry.problem = "kit '" + id + "' could not be read: " + e.what();
				entry.errors = { e.what() };
				entry.kit.reset();
			}
		}
	}

	ProjectSignKits LoadProjectSignKits(const SceneryProject &project, const std::filesystem::path &projectFolder)
	{
		ProjectSignKits loaded;
		loaded.projectFolder = projectFolder;
		for (const SignKitReference &reference : project.signKits)
		{
			ProjectSignKit &entry = loaded.kits[reference.id];
			entry.reference = reference;	// The last entry with an id is the one its signs use
			++entry.listed;
		}
		for (auto &[id, entry] : loaded.kits)
			ReadProjectSignKit(id, entry, projectFolder);
		return loaded;
	}

	bool ReloadProjectSignKit(ProjectSignKits &kits, const std::string_view id)
	{
		const auto it = kits.kits.find(id);
		if (it == kits.kits.end())
			return false;
		ProjectSignKit &entry = it->second;

		// What was read with it goes: its pieces (by folder) and its signs' verdicts (keyed "<id>\n...")
		if (!entry.folder.empty())
			kits.pieces.Forget(entry.folder);
		const std::string prefix = std::string(id) + '\n';
		for (auto verdict = kits.checked.lower_bound(prefix);
			verdict != kits.checked.end() && verdict->first.starts_with(prefix);)
		{
			verdict = kits.checked.erase(verdict);
		}

		ProjectSignKit fresh;
		fresh.reference = std::move(entry.reference);
		fresh.listed = entry.listed;
		entry = std::move(fresh);
		ReadProjectSignKit(it->first, entry, kits.projectFolder);
		return true;
	}

	namespace
	{
		/* @brief A folder made absolute and normal, no trailing separator; drive letters upper-case (Windows). */
		std::filesystem::path NormalFolder(const std::filesystem::path &folder)
		{
			std::error_code ec;
			std::filesystem::path normal = std::filesystem::absolute(folder, ec);
			if (ec)
				normal = folder;
			normal = normal.lexically_normal();
			if (!normal.has_filename() && normal.has_relative_path())
				normal = normal.parent_path();
#ifdef _WIN32
			// "g:" and "G:" are one drive: lexically_relative compares root names as written
			std::wstring root = normal.root_name().wstring();
			if (root.size() == 2 && root[1] == L':' && root[0] >= L'a' && root[0] <= L'z')
			{
				root[0] = static_cast<wchar_t>(root[0] - L'a' + L'A');
				normal = std::filesystem::path(root) / normal.root_directory() / normal.relative_path();
			}
#endif
			return normal;
		}
	}

	std::string MakeSignKitFolderReference(const std::filesystem::path &kitFolder,
		const std::filesystem::path &projectFolder)
	{
		if (kitFolder.empty())
			return {};
		try
		{
			const std::filesystem::path kit = NormalFolder(kitFolder);
			if (!projectFolder.empty())
			{
				// Empty between two drives (Windows) or a relative and an absolute path: the absolute path then
				const std::filesystem::path relative = kit.lexically_relative(NormalFolder(projectFolder));
				if (!relative.empty())
					return VFS::ToGenericUtf8(relative);
			}
			return VFS::ToGenericUtf8(kit);
		}
		catch (const std::exception &)
		{
			return VFS::ToGenericUtf8(kitFolder);
		}
	}

	std::vector<std::string> SignKitImport::Describe() const
	{
		std::vector<std::string> reasons = kitErrors;
		const std::string id = kit ? kit->id : std::string();
		for (const SignKitImportIssue issue : issues)
		{
			switch (issue)
			{
				case SignKitImportIssue::NoProjectFolder:
					reasons.emplace_back("the project has no folder yet: save it first (kit folders are kept relative "
						"to it)");
					break;
				case SignKitImportIssue::BadId:
					reasons.push_back("its id '" + id + "' can't name a folder in " + SIGN_KIT_OBJECTS_FOLDER + ": " +
						badIdReason);
					break;
				case SignKitImportIssue::Listed:
					reasons.push_back("the project lists sign kit '" + listedId + "' already (" + listedFolder +
						"): reload it instead");
					break;
				case SignKitImportIssue::ListedOtherCase:
					reasons.push_back("the project lists sign kit '" + listedId + "' (" + listedFolder + "), an id "
						"only letter case tells apart from '" + id + "'");
					break;
				case SignKitImportIssue::CopyExists:
					reasons.push_back(VFS::ToUtf8(copyTo) + " exists already");
					break;
				case SignKitImportIssue::CopyIntoItself:
					reasons.emplace_back("the project folder is inside the kit's folder: the kit can't be copied into "
						"itself");
					break;
			}
		}
		return reasons;
	}

	SignKitImport CheckSignKitImport(const SceneryProject &project, const std::filesystem::path &projectFolder,
		const std::filesystem::path &kitFolder, const bool copy)
	{
		SignKitImport import;
		try
		{
			import.folder = NormalFolder(kitFolder);
			XPlane::SignKitLoadResult loaded = XPlane::LoadSignKit(import.folder);
			import.kitErrors = std::move(loaded.errors);
			import.kit = std::move(loaded.kit);
			if (projectFolder.empty())
				import.issues.push_back(SignKitImportIssue::NoProjectFolder);
			if (!import.kit)
				return import;

			const std::string &id = import.kit->id;
			const std::string why = VFS::CheckPortableName(id);
			if (!why.empty())
			{
				import.issues.push_back(SignKitImportIssue::BadId);
				import.badIdReason = why;
			}

			// The entry signs use is the last with the id; a letter-case twin only when there is none
			const std::string lower = LowerAscii(id);
			bool exact = false;
			for (const SignKitReference &reference : project.signKits)
			{
				if (reference.id == id || (!exact && LowerAscii(reference.id) == lower && import.listedId.empty()))
				{
					exact |= reference.id == id;
					import.listedId = reference.id;
					import.listedFolder = reference.folder;
				}
			}
			if (!import.listedId.empty())
				import.issues.push_back(exact ? SignKitImportIssue::Listed : SignKitImportIssue::ListedOtherCase);

			import.reference.id = id;
			import.reference.name = import.kit->name;
			import.insideProject = !projectFolder.empty() && VFS::IsInside(import.folder, projectFolder);
			if (copy && !import.insideProject && !projectFolder.empty() && why.empty())
			{
				std::error_code ec;
				import.copyTo = NormalFolder(projectFolder) / SIGN_KIT_COPY_FOLDER / VFS::FromUtf8(id);
				if (std::filesystem::exists(import.copyTo, ec) && !ec)
					import.issues.push_back(SignKitImportIssue::CopyExists);
				if (VFS::IsInside(import.copyTo, import.folder))
					import.issues.push_back(SignKitImportIssue::CopyIntoItself);
				import.reference.folder = std::string(SIGN_KIT_COPY_FOLDER) + "/" + id;
			}
			else
				import.reference.folder = MakeSignKitFolderReference(import.folder, projectFolder);
		}
		catch (const std::exception &e)
		{
			import.kit.reset();
			import.kitErrors.push_back(std::string("the kit could not be read: ") + e.what());
		}
		return import;
	}

	bool CopySignKitFolder(const std::filesystem::path &from, const std::filesystem::path &to,
		SignKitCopyProgress *progress, std::string *error)
	{
		namespace fs = std::filesystem;
		fs::path partial;		// The copy until every file is there
		const auto fail = [error, &partial](std::string why)
		{
			if (!partial.empty())
			{
				std::error_code ec;
				fs::remove_all(partial, ec);
			}
			if (error)
				*error = std::move(why);
			return false;
		};
		const auto cancelled = [progress] { return progress && progress->cancel.load(); };
		try
		{
			std::error_code ec;
			if (from.empty() || to.empty())
				return fail("no folder to copy from or to");
			if (!fs::is_directory(from, ec))
				return fail(VFS::ToUtf8(from) + " isn't a folder");
			if (fs::exists(to, ec))
				return fail(VFS::ToUtf8(to) + " exists already");
			if (VFS::IsInside(to, from))
			{
				return fail(VFS::ToUtf8(to) + " is inside " + VFS::ToUtf8(from) +
					": a folder can't be copied into itself");
			}

			// Listed before anything is written, so nothing the copy makes is met while listing
			struct File
			{
				fs::path relative;
				uint64_t size = 0;
			};
			std::vector<File> files;
			std::vector<fs::path> folders;
			uint64_t total = 0;
			fs::recursive_directory_iterator it(from, fs::directory_options::skip_permission_denied, ec);
			for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
			{
				if (cancelled())
					return fail("cancelled");
				const fs::path relative = it->path().lexically_relative(from);
				std::error_code entry;
				if (it->is_directory(entry))
					folders.push_back(relative);
				else if (it->is_regular_file(entry))
				{
					const uint64_t size = static_cast<uint64_t>(it->file_size(entry));
					files.push_back({ relative, entry ? 0 : size });
					total += entry ? 0 : size;
				}
			}
			if (ec)
				return fail("could not list " + VFS::ToUtf8(from) + ": " + ec.message());
			if (progress)
			{
				progress->totalFiles = files.size();
				progress->totalBytes = total;
			}

			partial = to.parent_path() / VFS::FromUtf8("." + VFS::ToUtf8(to.filename()) + ".copying-" + MakeItemId());
			if (!fs::create_directories(partial, ec) || ec)
				return fail("could not create " + VFS::ToUtf8(partial) + (ec ? ": " + ec.message() : std::string()));
			for (const fs::path &folder : folders)
			{
				fs::create_directories(partial / folder, ec);
				if (ec)
					return fail("could not create " + VFS::ToUtf8(partial / folder) + ": " + ec.message());
			}
			for (const File &file : files)
			{
				if (cancelled())
					return fail("cancelled");
				if (!fs::copy_file(from / file.relative, partial / file.relative, ec) || ec)
				{
					return fail("could not copy " + VFS::ToUtf8(from / file.relative) + ": " +
						(ec ? ec.message() : std::string("unknown error")));
				}
				if (progress)
				{
					++progress->files;
					progress->bytes += file.size;
				}
			}
			fs::rename(partial, to, ec);
			if (ec)
				return fail("could not move the copy to " + VFS::ToUtf8(to) + ": " + ec.message());
			partial.clear();
			return true;
		}
		catch (const std::exception &e)
		{
			return fail(std::string("the kit could not be copied: ") + e.what());
		}
	}

	// -------------------------------------------------------
	// Road networks

	std::vector<std::pair<SceneryItem *, bool>> FindRoadsAt(SceneryProject &project, const std::string_view nodeId)
	{
		std::vector<std::pair<SceneryItem *, bool>> roads;
		if (nodeId.empty())
			return roads;
		project.ForEachItem([&](SceneryItem &item, int)
		{
			if (item.kind != ItemKind::Road)
				return true;
			if (item.startNode == nodeId)
				roads.emplace_back(&item, true);
			if (item.endNode == nodeId)
				roads.emplace_back(&item, false);
			return true;
		});
		return roads;
	}

	std::vector<std::string> SnapRoadEnds(SceneryProject &project)
	{
		std::map<std::string, std::pair<double, double>, std::less<>> nodes;
		project.ForEachItem([&nodes](const SceneryItem &item, int)
		{
			if (item.kind == ItemKind::RoadNode)
				nodes[item.id] = { item.latitude, item.longitude };
			return true;
		});

		std::vector<std::string> moved;
		project.ForEachItem([&](SceneryItem &item, int)
		{
			if (item.kind != ItemKind::Road || item.rings.empty() || item.rings[0].size() < 2)
				return true;
			bool changed = false;
			for (const bool start : { true, false })
			{
				const auto it = nodes.find(start ? item.startNode : item.endNode);
				if (it == nodes.end())
					continue;
				GeoNode &end = start ? item.rings[0].front() : item.rings[0].back();
				if (end.latitude == it->second.first && end.longitude == it->second.second)
					continue;
				end.latitude = it->second.first;	// Handles are offsets: they travel with the node
				end.longitude = it->second.second;
				changed = true;
			}
			if (changed)
				moved.push_back(item.id);
			return true;
		});
		return moved;
	}
}

// -------------------------------------------------------
