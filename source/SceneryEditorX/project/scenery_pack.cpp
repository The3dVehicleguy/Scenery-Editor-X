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
 * scenery_pack.cpp
 * -------------------------------------------------------
 * Created: 19/10/2026
 * -------------------------------------------------------
 */
#include "scenery_pack.h"
#include "project_dsf.h"
#include "project_io.h"
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/xplane/xp_airport_document.h>
#include <SceneryEditorX/xplane/xp_apt_geometry.h>
#include <SceneryEditorX/xplane/xp_dsf.h>
#include <SceneryEditorX/xplane/xp_obj8_writer.h>
#include <SceneryEditorX/xplane/xp_sign_kit.h>
#include <SceneryEditorX/utils/float_chars.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>

// -------------------------------------------------------

namespace SceneryEditorX::ProjectFile
{
	namespace fs = std::filesystem;

	namespace
	{
		constexpr double FEET_TO_METERS = 0.3048;
		constexpr const char *SOURCE = "source";	// The project folder, read-only
		constexpr const char *PACK = "pack";		// The pack being written

		bool Fail(std::string *error, std::string message)
		{
			if (error)
				*error = std::move(message);
			return false;
		}

		std::string_view Trim(std::string_view text)
		{
			while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
				text.remove_prefix(1);
			while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' || text.back() == '\n'))
				text.remove_suffix(1);
			return text;
		}

		bool HasControlCharacter(const std::string_view text)
		{
			return std::ranges::any_of(text, [](const char c) { return static_cast<unsigned char>(c) < 32; });
		}

		std::string ToLowerAscii(std::string text)
		{
			for (char &c : text)
			{
				if (c >= 'A' && c <= 'Z')
					c = static_cast<char>(c - 'A' + 'a');
			}
			return text;
		}

		bool EndsWithNoCase(const std::string &text, const std::string_view suffix)
		{
			return text.size() >= suffix.size() && ToLowerAscii(text.substr(text.size() - suffix.size())) == suffix;
		}

		/* @brief The airport (its id) each item sits under in the hierarchy; items outside airports are left out. */
		void MapItemsToAirports(const std::vector<SceneryItem> &items, const std::string &airport, std::unordered_map<std::string, std::string> &out)
		{
			for (const SceneryItem &item : items)
			{
				const std::string &owner = item.kind == ItemKind::Airport ? item.airportId : airport;
				if (!owner.empty())
					out[item.id] = owner;
				if (!item.children.empty())
					MapItemsToAirports(item.children, owner, out);
			}
		}

		/* @brief Every item with an art resource, depth-first. */
		void CollectResourceItems(const std::vector<SceneryItem> &items, std::vector<const SceneryItem *> &out)
		{
			for (const SceneryItem &item : items)
			{
				if (HasResource(item.kind) && !item.resource.empty())
					out.push_back(&item);
				CollectResourceItems(item.children, out);
			}
		}

		/* @brief True for a "+40-090" style 10x10 degree folder or "+41-084.dsf" style tile name (without the extension). */
		bool IsTileName(const std::string_view name, const size_t latDigits, const size_t lonDigits)
		{
			if (name.size() != 2 + latDigits + lonDigits)
				return false;
			const auto digits = [](const std::string_view part) { return std::ranges::all_of(part, [](const char c) { return c >= '0' && c <= '9'; }); };
			return (name[0] == '+' || name[0] == '-') && digits(name.substr(1, latDigits)) &&
				   (name[1 + latDigits] == '+' || name[1 + latDigits] == '-') && digits(name.substr(2 + latDigits));
		}

		/**
		 * @brief Files a text art asset names beside itself: textures (TEXTURE..., with the .dds / .png twin X-Plane
		 * swaps in), and the objects an .agp / .str / .fac places. Paths are relative to the asset's folder.
		 */
		std::vector<std::string> FindAssetReferences(const std::string &text)
		{
			static constexpr std::string_view EXTENSIONS[] = { ".png", ".dds", ".obj", ".agp", ".fac", ".for", ".pol", ".lin", ".str" };
			std::vector<std::string> out;
			size_t start = 0;
			while (start < text.size())
			{
				size_t end = text.find('\n', start);
				if (end == std::string::npos)
					end = text.size();
				const std::string_view line = Trim(std::string_view(text).substr(start, end - start));
				start = end + 1;

				// Tokens: the keyword, then the first one naming a file
				std::vector<std::string_view> tokens;
				for (size_t i = 0; i < line.size();)
				{
					while (i < line.size() && (line[i] == ' ' || line[i] == '\t'))
						++i;
					const size_t from = i;
					while (i < line.size() && line[i] != ' ' && line[i] != '\t')
						++i;
					if (i > from)
						tokens.push_back(line.substr(from, i - from));
				}
				if (tokens.size() < 2)
					continue;
				const std::string keyword(tokens[0]);
				if (!keyword.starts_with("TEXTURE") && keyword != "OBJECT" && keyword != "OBJ" && keyword != "FACADE" && keyword != "DECAL" && keyword != "DECAL_LIB")
					continue;
				for (size_t i = 1; i < tokens.size(); ++i)
				{
					const std::string token(tokens[i]);
					if (std::ranges::any_of(EXTENSIONS, [&token](const std::string_view extension) { return EndsWithNoCase(token, extension); }))
					{
						out.push_back(token);
						break;
					}
				}
			}
			return out;
		}

		/* @brief Copies a pack-relative asset (and what it names) from the project folder into the pack, once each. */
		bool CopyAsset(const VFS::FileSystem &vfs, const std::string &relative, std::set<std::string> &copied, ExportReport &report, std::string *error, const int depth = 0)
		{
			const std::string normalized = VFS::NormalizeRelative(relative);
			if (normalized.empty() || !copied.insert(ToLowerAscii(normalized)).second || depth > 4)
				return true;
			const std::string from = VFS::MakeVirtualPath(SOURCE, normalized);
			if (!vfs.Exists(from))
				return true;	// Its twin texture or a library file: nothing to copy
			const std::string to = VFS::MakeVirtualPath(PACK, normalized);
			if (!vfs.Copy(from, to, true, error))
				return false;
			if (const std::optional<fs::path> written = vfs.Resolve(to))
				report.written.push_back(*written);
			++report.assets;

			// What the asset names, beside it
			const bool textual = !EndsWithNoCase(normalized, ".png") && !EndsWithNoCase(normalized, ".dds");
			std::string text;
			if (textual && vfs.Read(from, text))
			{
				const size_t slash = normalized.rfind('/');
				const std::string folder = slash == std::string::npos ? std::string() : normalized.substr(0, slash + 1);
				for (const std::string &reference : FindAssetReferences(text))
				{
					const std::string path = folder + reference;
					if (!CopyAsset(vfs, path, copied, report, error, depth + 1))
						return false;
					// X-Plane loads foo.dds in place of foo.png (and the other way round) when it's there
					const std::string base = path.substr(0, path.size() - 4);
					if (EndsWithNoCase(path, ".png") && !CopyAsset(vfs, base + ".dds", copied, report, error, depth + 1))
						return false;
					if (EndsWithNoCase(path, ".dds") && !CopyAsset(vfs, base + ".png", copied, report, error, depth + 1))
						return false;
				}
			}
			return true;
		}

		// -------------------------------------------------------
		// Signs drawn with sign kits (see scenery_pack.h)

		constexpr const char *SIGN_OBJECTS = "objects/signs";	// Each kit's folder in the pack: objects/signs/<kit id>

		/* @brief FNV-1a 64: the part of a generated sign object's name that tells signs apart. */
		uint64_t Fnv1a64(const std::string_view text)
		{
			uint64_t hash = 14695981039346656037ull;
			for (const char c : text)
			{
				hash ^= static_cast<uint8_t>(c);
				hash *= 1099511628211ull;
			}
			return hash;
		}

		/* @brief True for "sign-<size digit>-<16 hex digits>.obj" (any case): a sign object an export generated. */
		bool IsGeneratedSignObjectName(const std::string_view name)
		{
			const std::string lower = ToLowerAscii(std::string(name));
			constexpr size_t DIGITS = 7;	// Where the hex digits start
			if (lower.size() != DIGITS + 16 + 4 || !lower.starts_with("sign-") || lower[5] < '0' || lower[5] > '9' ||
				lower[6] != '-' || !lower.ends_with(".obj"))
			{
				return false;
			}
			return std::all_of(lower.begin() + DIGITS, lower.begin() + DIGITS + 16,
				[](const char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
		}

		/* @brief A heading in [0, 360). */
		double NormalizeHeading(const double heading)
		{
			const double wrapped = std::fmod(heading, 360.0);
			return wrapped < 0.0 ? wrapped + 360.0 : wrapped;
		}

		/* @brief A layout error naming its kit, worded as the viewport words it ("kit 'x' can't show ..."). */
		std::string KitProblem(const std::string &kitId, std::string message)
		{
			constexpr std::string_view THE_KIT = "The kit ";
			if (message.starts_with(THE_KIT))
				return "kit '" + kitId + "' " + message.substr(THE_KIT.size());
			if (!message.empty() && message[0] >= 'A' && message[0] <= 'Z')
				message[0] = static_cast<char>(message[0] - 'A' + 'a');
			return "kit '" + kitId + "': " + message;
		}

		/* @brief A sign kit the export reads, by the id the project's signs name it by. */
		struct ExportKit
		{
			std::optional<XPlane::SignKit> kit;		// Empty when none of its signs can be placed (problem says why)
			XPlane::SignParseOptions parse;			// Accepts the kit's own glyph names
			std::string problem;
			std::string mount;						// Its folder, mounted read-only
			std::string folder;						// Its files in the pack: "objects/signs/<kit id>"
		};

		/* @brief One distinct kit sign (kit, size, padding and text): its generated object, or why there is none. */
		struct ExportSignObject
		{
			std::string kitId;
			std::string path;						// In the pack: "objects/signs/<kit id>/sign-<size>-<hash>.obj"
			std::string obj;						// The merged sign as OBJ8 text
			std::string problem;
			std::vector<XPlane::SignKitPlacement> supports;	// Placed as objects of their own (unless merged)
		};

		/* @brief An object the DSF places for a kit sign: its merged sign or one of its supports. */
		struct ExportSignPlacement
		{
			std::string path;						// In the pack
			double latitude = 0.0;
			double longitude = 0.0;
			double heading = 0.0;					// True degrees, [0, 360)
			std::string airport;					// Its filter (sim/filter/aptid)
		};

		/* @brief Kit signs of one airport that can't be placed for one reason. */
		struct KitSignProblem
		{
			size_t airport = 0;						// In GetAptFileAirports' order
			std::string problem;
			std::vector<size_t> signs;				// Their indices in the airport's signs
		};

		/* @brief What an export does with the signs drawn with sign kits. */
		struct KitSignPlan
		{
			std::map<std::string, ExportKit> kits;						// By id
			std::map<std::string, ExportSignObject> objects;			// By kit, size, padding and text
			std::set<std::pair<std::string, std::string>> supports;		// (kit id, piece) of every support placed
			std::vector<ExportSignPlacement> placements;
			std::vector<std::set<size_t>> placed;						// Per airport: signs placed as objects
			std::vector<std::string> warnings;
			size_t placedSigns = 0;
			size_t supportPlacements = 0;
			size_t notPlaced = 0;										// Kit signs left as X-Plane's signs
		};

		/* @brief Reads the kit a sign names (once): one the project lists, a portable folder name, loaded, mounted. */
		ExportKit &GetExportKit(KitSignPlan &plan, const std::string &id, const SceneryProject &project,
			const fs::path &projectFolder, VFS::FileSystem &vfs, std::map<std::string, std::string> &folderOwners)
		{
			const auto [it, added] = plan.kits.try_emplace(id);
			ExportKit &entry = it->second;
			if (!added)
				return entry;

			// A kit listed twice is the last one, as the editor reads them
			const auto reference = std::find_if(project.signKits.rbegin(), project.signKits.rend(),
				[&id](const SignKitReference &kit) { return kit.id == id; });
			if (reference == project.signKits.rend())
			{
				entry.problem = "kit '" + id + "' isn't one of the project's sign kits";
				return entry;
			}
			if (const std::string why = VFS::CheckPortableName(id); !why.empty())
			{
				entry.problem = "kit '" + id + "' can't name a folder in " + SIGN_OBJECTS + ": " + why;
				return entry;
			}
			if (projectFolder.empty())
			{
				entry.problem = "kit '" + id + "' can't be read: the project has no folder yet (save it first)";
				return entry;
			}
			const fs::path folder = (projectFolder / VFS::FromUtf8(reference->folder)).lexically_normal();
			XPlane::SignKitLoadResult loaded = XPlane::LoadSignKit(folder);
			if (!loaded.kit)
			{
				entry.problem = "kit '" + id + "' could not be read from " + VFS::ToUtf8(folder);
				if (!loaded.errors.empty())
					entry.problem += ": " + loaded.errors.front();
				if (loaded.errors.size() > 1)
					entry.problem += " (and " + std::to_string(loaded.errors.size() - 1) + " more problems)";
				return entry;
			}
			const auto [owner, first] = folderOwners.try_emplace(ToLowerAscii(id), id);
			if (!first)
			{
				entry.problem = "kit '" + id + "' and kit '" + owner->second + "' would share the folder " +
					SIGN_OBJECTS + "/" + id + " where letter case doesn't count (Windows, macOS): rename one";
				return entry;
			}
			entry.mount = "signkit-" + std::to_string(plan.kits.size());
			std::string error;
			if (!vfs.Mount(entry.mount, folder, true, &error))
			{
				entry.problem = "kit '" + id + "' can't be read from " + VFS::ToUtf8(folder) + ": " + error;
				return entry;
			}
			entry.parse = loaded.kit->GetParseOptions();
			entry.folder = std::string(SIGN_OBJECTS) + "/" + id;
			entry.kit = std::move(*loaded.kit);
			return entry;
		}

		/* @brief Lays out, merges and writes one distinct kit sign, named "sign-<size>-<FNV-1a 64 of hashed>.obj". */
		ExportSignObject MakeSignObject(const std::string &kitId, const ExportKit &kit, const XPlane::SignText &text,
			const int size, const XPlane::SignKitPadSide padding, const std::string &hashed, const std::string &key,
			XPlane::SignKitPieceCache &pieces, std::map<std::string, std::string> &names)
		{
			ExportSignObject made;
			made.kitId = kitId;
			XPlane::SignKitLayoutOptions options;
			options.shorterFace = padding;
			const XPlane::SignKitLayout layout = XPlane::LayoutKitSign(*kit.kit, text, size, options);
			if (!layout.errors.empty())
			{
				made.problem = KitProblem(kitId, layout.errors.front());
				return made;
			}
			XPlane::Obj8Data object;
			std::string error;
			if (!XPlane::BuildKitSignObject(*kit.kit, layout, pieces, object, &error))
			{
				made.problem = "kit '" + kitId + "': its pieces can't be merged: " + error;
				return made;
			}
			if (!XPlane::WriteObj8(object, made.obj, &error))
			{
				made.obj.clear();
				made.problem = "kit '" + kitId + "': the merged sign can't be written: " + error;
				return made;
			}

			char name[48];
			std::snprintf(name, sizeof(name), "sign-%d-%016llx.obj", size,
				static_cast<unsigned long long>(Fnv1a64(hashed)));
			made.path = kit.folder + "/" + name;
			const auto [owner, added] = names.try_emplace(ToLowerAscii(made.path), key);
			if (!added && owner->second != key)
			{
				made.obj.clear();
				made.problem = "kit '" + kitId + "': " + name + " would hold two different signs (their names collide)";
				return made;
			}
			if (!kit.kit->support.merge)
			{
				for (const XPlane::SignKitPlacement &placement : layout.pieces)
				{
					if (placement.part == XPlane::SignKitPart::Support)
						made.supports.push_back(placement);
				}
			}
			return made;
		}

		/**
		 * @brief Plans the kit signs of the airports apt.dat gets (GetAptFileAirports): reads the kits they name, makes
		 * one object per distinct sign and places it, with its supports, at each sign. Signs that can't be placed stay
		 * X-Plane's signs, each reason a warning per airport.
		 * @param aptDat Whether apt.dat is written (the warnings say what becomes of those signs).
		 */
		KitSignPlan PlanKitSigns(const SceneryProject &project, const std::vector<const ProjectAirport *> &airports,
			const fs::path &projectFolder, VFS::FileSystem &vfs, const bool aptDat)
		{
			KitSignPlan plan;
			plan.placed.resize(airports.size());
			std::map<std::string, std::string> folderOwners;	// Lower-case kit id -> kit id
			std::map<std::string, std::string> names;			// Lower-case object path -> its key
			std::vector<KitSignProblem> problems;
			XPlane::SignKitPieceCache pieces;

			for (size_t a = 0; a < airports.size(); ++a)
			{
				const ProjectAirport &airport = *airports[a];
				const std::vector<XPlane::AptSign> &signs = airport.airport.signs;
				for (size_t i = 0; i < signs.size(); ++i)
				{
					const XPlane::AptSign &sign = signs[i];
					const std::string kitId = ResolveSignKitId(sign, airport);
					if (kitId.empty())
						continue;
					const ExportKit &kit = GetExportKit(plan, kitId, project, projectFolder, vfs, folderOwners);
					std::string problem = kit.problem;
					const ExportSignObject *object = nullptr;
					if (kit.kit)
					{
						const XPlane::SignText text = XPlane::ParseSignText(sign.text, kit.parse);
						if (!text.IsValid())
						{
							problem = text.errors.empty() ? std::string("the sign has no glyphs") :
								"the sign text has errors: " + text.errors.front().message;
						}
						else
						{
							// One object for every sign showing the same glyphs at the same size and padding
							const XPlane::SignKitPadSide padding =
								XPlane::GetSignKitLayoutOptions(sign).shorterFace.value_or(kit.kit->shorterFace);
							const std::string hashed = std::string(padding == XPlane::SignKitPadSide::Start ? "start" :
								"end") + '\n' + XPlane::WriteSignText(text);
							const std::string key = kitId + '\n' + std::to_string(sign.size) + '\n' + hashed;
							auto it = plan.objects.find(key);
							if (it == plan.objects.end())
							{
								it = plan.objects.emplace(key, MakeSignObject(kitId, kit, text, sign.size, padding,
									hashed, key, pieces, names)).first;
							}
							if (it->second.problem.empty())
								object = &it->second;
							else
								problem = it->second.problem;
						}
					}
					if (!object)
					{
						++plan.notPlaced;
						const auto same = std::find_if(problems.begin(), problems.end(),
							[a, &problem](const KitSignProblem &known)
							{
								return known.airport == a && known.problem == problem;
							});
						if (same != problems.end())
							same->signs.push_back(i);
						else
							problems.push_back({ a, problem, { i } });
						continue;
					}

					// The merged sign at the sign; each support at its offset along the sign's +x turned by the
					// heading, +180 degrees for a back piece (the viewport's RowObjectPosition, projected around the
					// sign)
					plan.placed[a].insert(i);
					++plan.placedSigns;
					plan.placements.push_back({ object->path, sign.latitude, sign.longitude,
						NormalizeHeading(sign.heading), airport.airport.id });
					const XPlane::GeoProjection around(sign.latitude, sign.longitude);
					const XPlane::Point2 forward = XPlane::HeadingToDirection(sign.heading);
					for (const XPlane::SignKitPlacement &support : object->supports)
					{
						const double x = static_cast<double>(support.x);
						ExportSignPlacement &post = plan.placements.emplace_back();
						post.path = kit.folder + "/" + support.piece;
						around.ToGeo(XPlane::Point2{ -forward.z * x, forward.x * x }, post.latitude, post.longitude);
						post.heading = NormalizeHeading(static_cast<double>(sign.heading) +
							(support.back ? 180.0 : 0.0));
						post.airport = airport.airport.id;
						plan.supports.emplace(kitId, support.piece);
						++plan.supportPlacements;
					}
				}
			}

			// What kept signs from being placed: once per airport and reason
			for (const KitSignProblem &problem : problems)
			{
				const ProjectAirport &airport = *airports[problem.airport];
				const size_t first = problem.signs.front();
				const std::string &text = airport.airport.signs[first].text;
				const std::string sign = "sign " + std::to_string(first + 1) + " (" + text + ")";
				if (problem.signs.size() == 1)
				{
					plan.warnings.push_back(airport.airport.id + ": " + sign + " drawn with a sign kit was " +
						(aptDat ? "written as X-Plane's own sign" : "left out (apt.dat isn't written)") + ": " +
						problem.problem);
				}
				else
				{
					plan.warnings.push_back(airport.airport.id + ": " + std::to_string(problem.signs.size()) +
						" signs drawn with sign kits (" + sign + " and " + std::to_string(problem.signs.size() - 1) +
						" more) were " +
						(aptDat ? "written as X-Plane's own signs" : "left out (apt.dat isn't written)") + ": " +
						problem.problem);
				}
			}
			return plan;
		}

		/* @brief Copies a kit file to the same path in the kit's folder in the pack, once. False when a copy fails. */
		bool CopyKitFile(const VFS::FileSystem &vfs, const ExportKit &kit, const std::string &relative,
			std::set<std::string> &copied, ExportReport &report, std::string *error)
		{
			const std::string to = VFS::MakeVirtualPath(PACK, kit.folder + "/" + relative);
			if (!copied.insert(ToLowerAscii(to)).second)
				return true;
			const std::string from = VFS::MakeVirtualPath(kit.mount, relative);
			const std::optional<fs::path> source = vfs.Find(from);
			const std::optional<fs::path> target = vfs.Find(to);
			std::error_code ec;
			if (source && target && fs::equivalent(*source, *target, ec))
				return true;	// The kit is kept in the pack at that very place
			if (!vfs.Copy(from, to, true, error))
				return false;
			if (const std::optional<fs::path> written = vfs.Resolve(to))
				report.written.push_back(*written);
			++report.kitFiles;
			return true;
		}

		/**
		 * @brief Copies the textures a kit OBJ names (relative to its own folder in the kit), with the .dds / .png twin
		 * X-Plane loads in place of the name. A texture in neither spelling, or outside the kit, is a warning (once).
		 * @param where The OBJ's path in the kit ("" for a generated sign, which sits at the kit's root).
		 * @param named What names it, for the warning.
		 */
		bool CopyKitTextures(const VFS::FileSystem &vfs, const std::string &kitId, const ExportKit &kit,
			const std::string &where, const std::string &named, const std::string &obj, std::set<std::string> &copied,
			std::set<std::string> &warned, ExportReport &report, std::string *error)
		{
			const size_t slash = where.rfind('/');
			const std::string folder = slash == std::string::npos ? std::string() : where.substr(0, slash + 1);
			for (const std::string &reference : FindAssetReferences(obj))
			{
				bool escaped = false;
				const std::string path = VFS::NormalizeRelative(folder + reference, &escaped);
				if (escaped || path.empty())
				{
					if (warned.insert(kitId + '\n' + reference).second)
					{
						report.warnings.push_back("kit '" + kitId + "': " + named + " names " + reference +
							", which isn't in the kit folder: not copied");
					}
					continue;
				}
				std::vector<std::string> spellings = { path };
				if (EndsWithNoCase(path, ".png"))
					spellings.push_back(path.substr(0, path.size() - 4) + ".dds");
				else if (EndsWithNoCase(path, ".dds"))
					spellings.push_back(path.substr(0, path.size() - 4) + ".png");
				bool found = false;
				for (const std::string &spelling : spellings)
				{
					if (!vfs.Exists(VFS::MakeVirtualPath(kit.mount, spelling)))
						continue;
					found = true;
					if (!CopyKitFile(vfs, kit, spelling, copied, report, error))
						return false;
				}
				if (!found && warned.insert(kitId + '\n' + ToLowerAscii(path)).second)
				{
					report.warnings.push_back("kit '" + kitId + "': the texture " + path + " (named by " + named +
						") isn't in the kit folder: they draw without it");
				}
			}
			return true;
		}
	}

	const std::vector<std::string> &GetPackFolders()
	{
		static const std::vector<std::string> folders = { PACK_NAV_DATA, "objects", "textures" };
		return folders;
	}

	// -------------------------------------------------------
	// Coordinates

	bool ParseCoordinate(const std::string_view input, const bool latitude, double &value, std::string *error)
	{
		const char *what = latitude ? "latitude" : "longitude";
		std::string_view text = Trim(input);
		if (text.empty())
			return Fail(error, std::string("Enter the ") + what);

		// A hemisphere letter in place of the sign
		bool negative = false;
		bool hemisphere = false;
		if (const char last = static_cast<char>(text.back() & ~0x20); last == 'N' || last == 'S' || last == 'E' || last == 'W')
		{
			if (latitude != (last == 'N' || last == 'S'))
				return Fail(error, std::string("'") + text.back() + "' isn't a " + (latitude ? "latitude (N or S)" : "longitude (E or W)") + " hemisphere");
			negative = last == 'S' || last == 'W';
			hemisphere = true;
			text = Trim(text.substr(0, text.size() - 1));
		}

		if (!text.empty() && (text.front() == '+' || text.front() == '-'))
		{
			if (hemisphere)
				return Fail(error, "Use a sign or a hemisphere letter, not both");
			negative = text.front() == '-';
			text.remove_prefix(1);
		}

		const size_t dot = text.find('.');
		const std::string_view whole = text.substr(0, dot);
		const std::string_view decimals = dot == std::string_view::npos ? std::string_view() : text.substr(dot + 1);
		const auto digits = [](const std::string_view part) { return std::ranges::all_of(part, [](const char c) { return c >= '0' && c <= '9'; }); };
		if (whole.empty() || whole.size() > 3 || !digits(whole) || !digits(decimals) || (dot != std::string_view::npos && decimals.empty()))
			return Fail(error, std::string("Write the ") + what + " in decimal degrees, like " + (latitude ? "-50.50000000" : "122.30916667"));
		if (decimals.size() > COORDINATE_DECIMALS)
			return Fail(error, "Use at most " + std::to_string(COORDINATE_DECIMALS) + " decimal places");

		double magnitude = 0.0;
		const auto [end, ec] = Utils::FloatChars::FromChars(text.data(), text.data() + text.size(), magnitude);
		if (ec != std::errc() || end != text.data() + text.size())
			return Fail(error, std::string("Write the ") + what + " in decimal degrees");
		const double limit = latitude ? 90.0 : 180.0;
		if (magnitude > limit)
			return Fail(error, std::string("A ") + what + " lies between -" + (latitude ? "90 and 90" : "180 and 180"));
		value = negative ? -magnitude : magnitude;
		return true;
	}

	std::string FormatCoordinate(const double value)
	{
		char text[32];
		std::snprintf(text, sizeof(text), "%.8f", value == 0.0 ? 0.0 : value);
		std::string out = text;
		if (out.starts_with("-") && std::ranges::all_of(out.substr(1), [](const char c) { return c == '0' || c == '.'; }))
			out.erase(0, 1);	// No "-0.00000000"
		return out;
	}

	// -------------------------------------------------------
	// New airport projects

	std::string MakeDefaultProjectName(const std::string_view icao, const std::string_view name)
	{
		const std::string id(Trim(icao));
		const std::string title(Trim(name));
		if (id.empty())
			return VFS::MakePortableName(title, "New Airport");
		return VFS::MakePortableName(title.empty() ? id : id + " - " + title, "New Airport");
	}

	fs::path GetNewProjectFolder(const NewAirportProject &spec)
	{
		const std::string name = Trim(spec.projectName).empty() ? MakeDefaultProjectName(spec.icao, spec.name) : std::string(Trim(spec.projectName));
		return spec.location / VFS::FromUtf8(name);
	}

	std::vector<FieldProblem> ValidateNewAirportProject(const NewAirportProject &spec)
	{
		std::vector<FieldProblem> problems;
		const auto problem = [&problems](const char *field, std::string message) { problems.push_back({ field, std::move(message) }); };

		const std::string_view icao = Trim(spec.icao);
		if (icao.empty())
			problem("icao", "Enter the airport's ICAO code");
		else if (icao.size() < 3 || icao.size() > 7)
			problem("icao", "An airport code has 3 to 7 letters and digits");
		else if (!std::ranges::all_of(icao, [](const char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }))
			problem("icao", "Use capital letters A-Z and digits only");

		if (Trim(spec.name).empty())
			problem("name", "Enter the airport's name");
		else if (HasControlCharacter(spec.name))
			problem("name", "The name can't hold tabs or line breaks");
		if (Trim(spec.country).empty())
			problem("country", "Enter the country");
		else if (HasControlCharacter(spec.country))
			problem("country", "The country can't hold tabs or line breaks");
		if (HasControlCharacter(spec.city))
			problem("city", "The city can't hold tabs or line breaks");
		if (HasControlCharacter(spec.state))
			problem("state", "The state, province or county can't hold tabs or line breaks");

		if (!std::isfinite(spec.latitude) || spec.latitude < -90.0 || spec.latitude > 90.0)
			problem("latitude", "A latitude lies between -90 and 90");
		if (!std::isfinite(spec.longitude) || spec.longitude < -180.0 || spec.longitude > 180.0)
			problem("longitude", "A longitude lies between -180 and 180");
		if (spec.latitude == 0.0 && spec.longitude == 0.0)
			problem("latitude", "0, 0 is in the open ocean: enter the airport's reference point");
		if (!std::isfinite(spec.elevationFeet) || spec.elevationFeet < MIN_ELEVATION_FEET || spec.elevationFeet > MAX_ELEVATION_FEET)
			problem("elevation", "Enter an elevation between " + std::to_string(static_cast<int>(MIN_ELEVATION_FEET)) + " and " + std::to_string(static_cast<int>(MAX_ELEVATION_FEET)) + " feet");

		const std::string name = Trim(spec.projectName).empty() ? MakeDefaultProjectName(spec.icao, spec.name) : std::string(Trim(spec.projectName));
		if (const std::string why = VFS::CheckPortableName(name); !why.empty())
			problem("projectName", why);

		std::error_code ec;
		if (spec.location.empty())
			problem("location", "Choose the folder the project goes in");
		else if (!fs::is_directory(spec.location, ec))
			problem("location", VFS::ToUtf8(spec.location) + " doesn't exist");
		else if (VFS::CheckPortableName(name).empty())
		{
			const fs::path folder = spec.location / VFS::FromUtf8(name);
			if (fs::exists(folder, ec) && (!fs::is_directory(folder, ec) || !fs::is_empty(folder, ec)))
				problem("projectName", VFS::ToUtf8(folder.filename()) + " already exists there: choose another name or location");
		}
		return problems;
	}

	SceneryProject MakeAirportProject(const NewAirportProject &spec)
	{
		const fs::path folder = GetNewProjectFolder(spec);
		SceneryProject project = MakeNewProject(VFS::ToUtf8(folder.filename()));
		project.info.packageName = project.info.name;
		project.info.author = spec.author;
		project.info.description = std::string(Trim(spec.name)) + " (" + std::string(Trim(spec.icao)) + ")";

		project.datum.latitude = spec.latitude;
		project.datum.longitude = spec.longitude;
		project.datum.elevation = spec.elevationFeet * FEET_TO_METERS;
		project.datum.valid = true;

		const std::string id(Trim(spec.icao));
		const std::string name(Trim(spec.name));
		const int elevationFt = static_cast<int>(std::lround(spec.elevationFeet));
		XPlane::AptAirport airport;
		if (spec.starterLayout)
			airport = XPlane::MakeNewAirport(id, name, spec.latitude, spec.longitude, spec.type, elevationFt);
		else
		{
			airport.type = spec.type;
			airport.id = id;
			airport.name = name;
			airport.elevationFt = elevationFt;
			airport.SetMetadata("gui_label", "2D");
			if (id.size() == 4 && std::ranges::all_of(id, [](const char c) { return c >= 'A' && c <= 'Z'; }))
				airport.SetMetadata("icao_code", id);
		}

		// The reference point at full precision, then the place names; written in key order like WorldEditor
		airport.SetMetadata("datum_lat", FormatCoordinate(spec.latitude));
		airport.SetMetadata("datum_lon", FormatCoordinate(spec.longitude));
		airport.SetMetadata("country", std::string(Trim(spec.country)));
		if (!Trim(spec.city).empty())
			airport.SetMetadata("city", std::string(Trim(spec.city)));
		if (!Trim(spec.state).empty())
			airport.SetMetadata("state", std::string(Trim(spec.state)));
		std::ranges::stable_sort(airport.metadata, [](const XPlane::AptMetadata &a, const XPlane::AptMetadata &b) { return a.key < b.key; });

		ProjectAirport entry;
		entry.airport = std::move(airport);
		project.airports.push_back(std::move(entry));
		NormalizeProject(project);		// Places the airport at the top of the hierarchy
		return project;
	}

	bool CreateAirportProject(const NewAirportProject &spec, fs::path &projectFile, std::string *error)
	{
		if (const std::vector<FieldProblem> problems = ValidateNewAirportProject(spec); !problems.empty())
			return Fail(error, problems.front().message);

		const fs::path folder = GetNewProjectFolder(spec);
		VFS::FileSystem vfs;
		if (!vfs.Mount(PACK, folder, false, error))
			return false;
		for (const std::string &name : GetPackFolders())
		{
			if (!vfs.CreateFolders(VFS::MakeVirtualPath(PACK, name), error))
				return false;
		}

		const SceneryProject project = MakeAirportProject(spec);
		projectFile = folder / VFS::FromUtf8(project.info.name + EDX_EXTENSION);
		std::vector<std::string> warnings;
		if (!SaveProjectFile(projectFile, project, ProjectFormat::Edx, &warnings, error))
			return false;
		WriteGitFiles(folder);
		return true;
	}

	// -------------------------------------------------------
	// New scenery and library projects

	fs::path GetNewProjectFolder(const NewSceneryProject &spec)
	{
		return spec.location / VFS::FromUtf8(VFS::MakePortableName(std::string(Trim(spec.name)), spec.kind == ProjectKind::Library ? "New Library" : "New Scenery"));
	}

	std::vector<FieldProblem> ValidateNewSceneryProject(const NewSceneryProject &spec)
	{
		std::vector<FieldProblem> problems;
		const auto problem = [&problems](const char *field, std::string message) { problems.push_back({ field, std::move(message) }); };

		const std::string name(Trim(spec.name));
		if (name.empty())
			problem("name", "Enter the project's name");
		else if (const std::string why = VFS::CheckPortableName(name); !why.empty())
			problem("name", why);

		if (spec.hasReferencePoint)
		{
			if (!std::isfinite(spec.latitude) || spec.latitude < -90.0 || spec.latitude > 90.0)
				problem("latitude", "A latitude lies between -90 and 90");
			if (!std::isfinite(spec.longitude) || spec.longitude < -180.0 || spec.longitude > 180.0)
				problem("longitude", "A longitude lies between -180 and 180");
			if (spec.latitude == 0.0 && spec.longitude == 0.0)
				problem("latitude", "0, 0 is in the open ocean: enter where the scenery is, or leave the reference point out");
			const double feet = spec.elevationMeters / FEET_TO_METERS;
			if (!std::isfinite(spec.elevationMeters) || feet < MIN_ELEVATION_FEET || feet > MAX_ELEVATION_FEET)
				problem("elevation", "Enter an elevation between " + std::to_string(static_cast<int>(MIN_ELEVATION_FEET * FEET_TO_METERS)) + " and " +
					std::to_string(static_cast<int>(MAX_ELEVATION_FEET * FEET_TO_METERS)) + " meters");
		}

		std::error_code ec;
		if (spec.location.empty())
			problem("location", "Choose the folder the project goes in");
		else if (!fs::is_directory(spec.location, ec))
			problem("location", VFS::ToUtf8(spec.location) + " doesn't exist");
		else if (!name.empty() && VFS::CheckPortableName(name).empty())
		{
			const fs::path folder = GetNewProjectFolder(spec);
			if (fs::exists(folder, ec) && (!fs::is_directory(folder, ec) || !fs::is_empty(folder, ec)))
				problem("name", VFS::ToUtf8(folder.filename()) + " already exists there: choose another name or location");
		}
		return problems;
	}

	SceneryProject MakeSceneryProject(const NewSceneryProject &spec)
	{
		const fs::path folder = GetNewProjectFolder(spec);
		SceneryProject project = MakeNewProject(VFS::ToUtf8(folder.filename()), spec.kind);
		project.info.packageName = project.info.name;
		project.info.author = spec.author;
		project.info.description = spec.description;
		if (spec.hasReferencePoint)
		{
			project.datum.latitude = spec.latitude;
			project.datum.longitude = spec.longitude;
			project.datum.elevation = spec.elevationMeters;
			project.datum.valid = true;
		}
		return project;
	}

	bool CreateSceneryProject(const NewSceneryProject &spec, fs::path &projectFile, std::string *error)
	{
		if (const std::vector<FieldProblem> problems = ValidateNewSceneryProject(spec); !problems.empty())
			return Fail(error, problems.front().message);

		const fs::path folder = GetNewProjectFolder(spec);
		VFS::FileSystem vfs;
		if (!vfs.Mount(PACK, folder, false, error))
			return false;
		// A library has no Earth nav data of its own
		for (const std::string &name : GetPackFolders())
		{
			if (spec.kind == ProjectKind::Library && name == PACK_NAV_DATA)
				continue;
			if (!vfs.CreateFolders(VFS::MakeVirtualPath(PACK, name), error))
				return false;
		}

		const SceneryProject project = MakeSceneryProject(spec);
		projectFile = folder / VFS::FromUtf8(project.info.name + EDX_EXTENSION);
		std::vector<std::string> warnings;
		if (!SaveProjectFile(projectFile, project, ProjectFormat::Edx, &warnings, error))
			return false;
		WriteGitFiles(folder);
		return true;
	}

	// -------------------------------------------------------
	// Export

	bool ExportSceneryPack(const SceneryProject &project, const fs::path &projectFolder, const fs::path &packFolder, const ExportOptions &options,
		ExportReport &report, std::string *error)
	{
		report = ExportReport();
		if (packFolder.empty())
			return Fail(error, "Choose the scenery pack folder to export to");
		for (const fs::path &guarded : options.protectedFolders)
		{
			if (!guarded.empty() && VFS::IsInside(packFolder, guarded))
				return Fail(error, VFS::ToUtf8(packFolder) + " belongs to X-Plane itself: export into Custom Scenery or another folder");
		}

		VFS::FileSystem vfs;
		if (!vfs.Mount(PACK, packFolder, false, error))
			return false;
		const bool sameFolder = !projectFolder.empty() && VFS::IsInside(packFolder, projectFolder) && VFS::IsInside(projectFolder, packFolder);
		if (!projectFolder.empty())
			vfs.Mount(SOURCE, projectFolder, true);

		report.problems = ValidateProject(project);
		for (const std::string &name : GetPackFolders())
		{
			if (name == PACK_NAV_DATA && !vfs.CreateFolders(VFS::MakeVirtualPath(PACK, name), error))
				return false;
		}

		const auto write = [&](const std::string &virtualPath, const std::string_view bytes)
		{
			if (!vfs.Write(virtualPath, bytes, error))
				return false;
			if (const std::optional<fs::path> path = vfs.Resolve(virtualPath))
				report.written.push_back(*path);
			return true;
		};

		// Signs drawn with sign kits: placed as their kit's objects with the DSF tiles, else X-Plane's own signs
		const std::vector<const ProjectAirport *> aptAirports = GetAptFileAirports(project);
		KitSignPlan kitPlan;
		if (options.dsf)
		{
			kitPlan = PlanKitSigns(project, aptAirports, projectFolder, vfs, options.aptDat);
			report.warnings.insert(report.warnings.end(), kitPlan.warnings.begin(), kitPlan.warnings.end());
		}

		// Earth nav data/apt.dat
		if (options.aptDat)
		{
			std::vector<std::string> kitWarnings;
			XPlane::AptFile apt = BuildAptFile(project, options.dsf ? nullptr : &kitWarnings);
			if (options.dsf)
			{
				// A sign placed as its kit's objects isn't a row: X-Plane would draw its own sign in the same place
				for (size_t a = 0; a < apt.airports.size() && a < kitPlan.placed.size(); ++a)
				{
					const std::set<size_t> &placed = kitPlan.placed[a];
					std::vector<XPlane::AptSign> &signs = apt.airports[a].signs;
					if (placed.empty())
						continue;
					std::vector<XPlane::AptSign> kept;
					kept.reserve(signs.size());
					for (size_t i = 0; i < signs.size(); ++i)
					{
						if (!placed.contains(i))
							kept.push_back(std::move(signs[i]));
					}
					signs = std::move(kept);
				}
				report.kitSignsAsXPlaneSigns = kitPlan.notPlaced;
			}
			else
			{
				for (const ProjectAirport *airport : aptAirports)
					report.kitSignsAsXPlaneSigns += XPlane::CountKitSigns(airport->airport, airport->defaultSignKit);
				report.warnings.insert(report.warnings.end(), kitWarnings.begin(), kitWarnings.end());
			}
			if (apt.airports.empty())
			{
				if (!project.airports.empty())
					report.warnings.push_back("Every airport is hidden: apt.dat wasn't written");
			}
			else
			{
				if (!write(VFS::MakeVirtualPath(PACK, std::string(PACK_NAV_DATA) + "/apt.dat"), XPlane::WriteAptDat(apt)))
					return false;
				report.airports = apt.airports.size();
			}
		}

		// Earth nav data/<10x10>/<1x1>.dsf: the overlay, airport content filtered by its airport
		std::set<std::string> tilesWritten, signObjectsWritten;
		if (options.dsf)
		{
			DsfConversionOptions conversionOptions;
			conversionOptions.includeObjects = true;
			conversionOptions.includeHidden = options.includeHidden;
			DsfConversion conversion = BuildProjectDsf(project, conversionOptions);
			report.warnings.insert(report.warnings.end(), conversion.warnings.begin(), conversion.warnings.end());

			// sim/filter/aptid per airport that owns placements; each placement points at its airport's
			std::unordered_map<std::string, std::string> owners;
			MapItemsToAirports(project.items, std::string(), owners);
			std::map<std::string, int32_t> filters;
			std::vector<std::pair<std::string, std::string>> filterProperties;
			const auto filterOfAirport = [&](const std::string &airport) -> int32_t
			{
				const auto [it, added] = filters.try_emplace(airport, static_cast<int32_t>(filters.size()));
				if (added)
					filterProperties.emplace_back("sim/filter/aptid", airport);
				return it->second;
			};
			const auto filterOf = [&](const std::string &itemId) -> int32_t
			{
				const auto owner = owners.find(itemId);
				return owner == owners.end() ? -1 : filterOfAirport(owner->second);
			};
			for (size_t i = 0; i < conversion.dsf.objects.size() && i < conversion.objectItems.size(); ++i)
				conversion.dsf.objects[i].filter = filterOf(conversion.objectItems[i]);
			for (size_t i = 0; i < conversion.dsf.polygons.size() && i < conversion.polygonItems.size(); ++i)
				conversion.dsf.polygons[i].filter = filterOf(conversion.polygonItems[i]);
			for (size_t i = 0; i < conversion.dsf.roads.size() && i < conversion.roadItems.size(); ++i)
				conversion.dsf.roads[i].filter = filterOf(conversion.roadItems[i]);

			// Kit signs' objects and supports, after the items', filtered to their airports
			std::map<std::string, uint32_t> kitDefinitions;
			for (const ExportSignPlacement &placement : kitPlan.placements)
			{
				auto [definition, added] = kitDefinitions.try_emplace(placement.path, 0u);
				if (added)
				{
					std::vector<std::string> &definitions = conversion.dsf.objectDefinitions;
					const auto known = std::find(definitions.begin(), definitions.end(), placement.path);
					definition->second = static_cast<uint32_t>(known - definitions.begin());
					if (known == definitions.end())
						definitions.push_back(placement.path);
				}
				XPlane::DsfObjectPlacement &object = conversion.dsf.objects.emplace_back();
				object.definition = definition->second;
				object.latitude = placement.latitude;
				object.longitude = placement.longitude;
				object.heading = placement.heading;
				object.filter = filterOfAirport(placement.airport);
			}
			report.kitSigns = kitPlan.placedSigns;
			report.kitSignSupports = kitPlan.supportPlacements;

			// Their files: the generated sign objects, and the kit's textures and support pieces beside them
			std::set<std::string> kitCopied, kitWarned;
			for (const auto &[key, object] : kitPlan.objects)
			{
				if (!object.problem.empty())
					continue;
				const std::string path = VFS::MakeVirtualPath(PACK, object.path);
				if (!write(path, object.obj))
					return false;
				signObjectsWritten.insert(ToLowerAscii(path));
				++report.kitSignObjects;
				const ExportKit &kit = kitPlan.kits.at(object.kitId);
				if (!CopyKitTextures(vfs, object.kitId, kit, std::string(), "its sign objects", object.obj, kitCopied,
					kitWarned, report, error))
				{
					return false;
				}
			}
			for (const auto &[kitId, piece] : kitPlan.supports)
			{
				const ExportKit &kit = kitPlan.kits.at(kitId);
				if (!CopyKitFile(vfs, kit, piece, kitCopied, report, error))
					return false;
				std::string text;
				if (vfs.Read(VFS::MakeVirtualPath(kit.mount, piece), text) &&
					!CopyKitTextures(vfs, kitId, kit, piece, piece, text, kitCopied, kitWarned, report, error))
				{
					return false;
				}
			}

			// WorldEditor's header: bounds (set per tile), planet, creation agent, overlay, airport filters, then exclusions
			std::vector<std::pair<std::string, std::string>> properties = {
				{ "sim/planet", "earth" }, { "sim/creation_agent", options.creationAgent }, { "sim/overlay", "1" } };
			properties.insert(properties.end(), filterProperties.begin(), filterProperties.end());
			for (const auto &property : conversion.dsf.properties)
			{
				if (property.first != "sim/overlay" && property.first != "sim/planet" && property.first != "sim/creation_agent" &&
					property.first != "sim/west" && property.first != "sim/east" && property.first != "sim/north" && property.first != "sim/south")
					properties.push_back(property);
			}
			conversion.dsf.properties = std::move(properties);

			for (XPlane::DsfFile &tile : XPlane::SplitDsfByTile(conversion.dsf, &report.warnings))
			{
				// SplitDsfByTile puts the bounds first (the overlay flag no longer leads): match WorldEditor's order
				std::stable_partition(tile.properties.begin(), tile.properties.end(), [](const auto &property)
				{
					return property.first == "sim/west" || property.first == "sim/east" || property.first == "sim/north" || property.first == "sim/south";
				});

				std::vector<uint8_t> bytes;
				std::string reason;
				const std::string name = XPlane::GetDsfTileName(tile.south + 0.5, tile.west + 0.5);
				if (!XPlane::WriteDsf(tile, bytes, &reason))
					return Fail(error, "DSF tile " + name + ": " + reason);
				const std::string path = VFS::MakeVirtualPath(PACK, std::string(PACK_NAV_DATA) + "/" + XPlane::GetDsfTileFolderName(tile.south + 0.5, tile.west + 0.5) + "/" + name + ".dsf");
				if (!write(path, std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size())))
					return false;
				tilesWritten.insert(ToLowerAscii(path));
				++report.tiles;
				report.objects += tile.objects.size();
				report.polygons += tile.polygons.size();
			}
		}

		// Tiles an earlier export wrote that this one didn't
		for (const VFS::Entry &folder : vfs.List(VFS::MakeVirtualPath(PACK, PACK_NAV_DATA)))
		{
			if (!folder.directory || !IsTileName(folder.name, 2, 3))
				continue;
			for (const VFS::Entry &file : vfs.List(folder.path))
			{
				if (file.directory || !EndsWithNoCase(file.name, ".dsf") || !IsTileName(file.name.substr(0, file.name.size() - 4), 2, 3) || tilesWritten.contains(ToLowerAscii(file.path)))
					continue;
				if (options.removeStaleTiles && options.dsf)
				{
					const std::optional<fs::path> physical = vfs.Find(file.path);
					if (!vfs.Remove(file.path, error))
						return false;
					if (physical)
						report.removed.push_back(*physical);
				}
				else
					report.warnings.push_back(std::string(PACK_NAV_DATA) + "/" + folder.name + "/" + file.name + " is left from an earlier export: the project places nothing there now");
			}
		}

		// Sign objects an earlier export generated that no sign uses now (only exports write sign-*.obj there; a kit's
		// own files are never named so). Without the DSF tiles the old tiles still place them: left alone.
		if (options.dsf)
		{
			for (const VFS::Entry &folder : vfs.List(VFS::MakeVirtualPath(PACK, SIGN_OBJECTS)))
			{
				if (!folder.directory)
					continue;
				size_t stale = 0;
				for (const VFS::Entry &file : vfs.List(folder.path))
				{
					if (file.directory || !IsGeneratedSignObjectName(file.name) ||
						signObjectsWritten.contains(ToLowerAscii(file.path)))
					{
						continue;
					}
					if (!options.removeStaleTiles)
					{
						++stale;
						continue;
					}
					const std::optional<fs::path> physical = vfs.Find(file.path);
					if (!vfs.Remove(file.path, error))
						return false;
					if (physical)
						report.removed.push_back(*physical);
				}
				if (stale > 0)
				{
					report.warnings.push_back(std::string(SIGN_OBJECTS) + "/" + folder.name + ": " +
						(stale == 1 ? std::string("1 sign object is") : std::to_string(stale) + " sign objects are") +
						" left from an earlier export: no sign uses them now");
				}
			}
		}

		// The pack's own art: copied from the project folder when the pack is somewhere else; the rest comes from libraries
		std::vector<const SceneryItem *> resourceItems;
		CollectResourceItems(project.items, resourceItems);
		std::set<std::string> resources, copied;
		for (const SceneryItem *item : resourceItems)
		{
			const std::string resource = VFS::NormalizeRelative(item->resource);
			if (!resources.insert(ToLowerAscii(resource)).second)
				continue;
			const bool local = !projectFolder.empty() && vfs.Exists(VFS::MakeVirtualPath(SOURCE, resource));
			if (!local)
			{
				++report.libraryResources;
				const bool fromLibrary = !item->library.empty() || resource.starts_with("lib/") || (options.isLibraryPath && options.isLibraryPath(item->resource));
				if (!fromLibrary && !projectFolder.empty())
					report.warnings.push_back(resource + " is neither in the project folder nor in a library X-Plane has");
				continue;
			}
			if (!sameFolder && options.copyAssets && !CopyAsset(vfs, resource, copied, report, error))
				return false;
		}

		// library.txt for library projects
		if (options.library && project.library)
		{
			if (!write(VFS::MakeVirtualPath(PACK, "library.txt"), WriteLibraryText(*project.library)))
				return false;
		}

		// earth.wed.xml so WorldEditor can open the pack
		if (options.wed)
		{
			const std::optional<fs::path> path = vfs.Resolve(VFS::MakeVirtualPath(PACK, WED_FILE_NAME));
			std::vector<std::string> warnings;
			if (!path || !SaveProjectFile(*path, project, ProjectFormat::Wed, &warnings, error))
				return false;
			report.written.push_back(*path);
			report.warnings.insert(report.warnings.end(), warnings.begin(), warnings.end());
		}
		return true;
	}
}

// -------------------------------------------------------
