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
 * mesh_pack.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "mesh_pack.h"
#include "pack_art.h"
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/xplane/xp_base_mesh.h>
#include <SceneryEditorX/xplane/xp_text.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <set>
#include <system_error>

// -------------------------------------------------------

namespace SceneryEditorX::ProjectFile
{
	namespace fs = std::filesystem;

	namespace
	{
		constexpr const char *SOURCE = "source";	// The source tile's scenery pack, read-only
		constexpr const char *WATER = "terrain_Water";	// X-Plane's own water: not a file

		bool Fail(std::string *error, std::string message)
		{
			if (error)
				*error = std::move(message);
			return false;
		}

		bool IsCancelled(const MeshPackOptions &options)
		{
			return options.cancel && options.cancel->load(std::memory_order_relaxed);
		}

		/* @brief Reads the whole of what's asked for unless the file ends first; the bytes read. */
		size_t ReadBlock(std::ifstream &file, std::vector<char> &block)
		{
			file.read(block.data(), static_cast<std::streamsize>(block.size()));
			return static_cast<size_t>(file.gcount());
		}

		bool HasSameContents(const fs::path &a, const fs::path &b)
		{
			std::error_code ec;
			if (fs::file_size(a, ec) != fs::file_size(b, ec) || ec)
				return false;
			std::ifstream first(a, std::ios::binary), second(b, std::ios::binary);
			std::vector<char> one(1 << 20), two(1 << 20);
			while (first && second)
			{
				const size_t read = ReadBlock(first, one);
				if (read != ReadBlock(second, two) || std::memcmp(one.data(), two.data(), read) != 0)
					return false;
				if (read < one.size())
					return first.eof() && second.eof();
			}
			return false;
		}

		bool HasSameContents(const fs::path &path, const std::vector<uint8_t> &bytes)
		{
			std::error_code ec;
			if (fs::file_size(path, ec) != bytes.size() || ec)
				return false;
			std::ifstream file(path, std::ios::binary);
			std::vector<char> block(1 << 20);		// A tile can take hundreds of megabytes, and is in memory twice already
			for (size_t at = 0; file;)
			{
				const size_t read = ReadBlock(file, block);
				if (read > bytes.size() - at || std::memcmp(block.data(), bytes.data() + at, read) != 0)
					return false;
				at += read;
				if (read < block.size())
					return file.eof() && at == bytes.size();
			}
			return false;
		}

		/** @brief True when a name is taken: a link whose target is missing (a drive that isn't connected) is there all the same, and stays. */
		bool IsTaken(const fs::path &path)
		{
			std::error_code ec;
			return fs::exists(fs::symlink_status(path, ec));
		}

		/** @brief Removes a file this export has written. */
		bool RemoveMade(const fs::path &path, std::error_code &ec)
		{
			if (fs::remove(path, ec) || !ec)
				return true;
			// A copy is read-only when its source is, and Windows doesn't always remove those
			std::error_code ignored;
			fs::permissions(path, fs::perms::owner_write, fs::perm_options::add, ignored);
			return fs::remove(path, ec) || !ec;
		}

		/** @brief Removes the files and folders an export made, unless it got to the end. Files that stay are named after the error. */
		class Rollback
		{
		public:
			explicit Rollback(std::string *error) : m_Error(error) {}
			Rollback(const Rollback &) = delete;
			Rollback &operator=(const Rollback &) = delete;

			~Rollback()
			{
				if (m_Kept)
					return;
				std::error_code ec, reason;
				const fs::path *first = nullptr;
				size_t remaining = 0;	// Files that couldn't be removed; the message names the first and counts the others
				for (const fs::path &path : m_Made)
				{
					if (RemoveMade(path, ec))
						continue;
					if (++remaining > 1)
						continue;
					first = &path;
					reason = ec;
				}
				if (first && m_Error)
				{
					try
					{
						*m_Error += "; " + VFS::ToUtf8(*first) + (remaining > 1 ? " and " + std::to_string(remaining - 1) + " more" : "") + " couldn't be removed again: " + reason.message();
					}
					catch (const std::exception &)
					{
						// Out of memory: what stopped the export matters more
					}
				}
				for (auto it = m_Folders.rbegin(); it != m_Folders.rend(); ++it)
					fs::remove(*it, ec);		// Only empty ones go
			}

			/* @brief Creates a folder and its parents, noting those that weren't there. */
			bool MakeFolders(const fs::path &folder, std::string *error)
			{
				std::vector<fs::path> missing;
				for (fs::path path = folder; !path.empty() && !IsTaken(path); path = path.parent_path())
				{
					missing.push_back(path);
					if (path == path.parent_path())
						break;
				}
				m_Folders.insert(m_Folders.end(), missing.rbegin(), missing.rend());	// First: it may get only some of them made
				return VFS::CreateFolders(folder, error);
			}

			/** @brief Notes a file this export has written, never one that was there. */
			void Add(const fs::path &file) { m_Made.push_back(file); }
			void Keep() { m_Kept = true; }

		private:
			std::string *m_Error;
			std::vector<fs::path> m_Made;
			std::vector<fs::path> m_Folders;	// Parents first
			bool m_Kept = false;
		};

		constexpr size_t DSF_FOOTER = 16;							// Its MD5
		const std::string NO_CHECKSUM(2 * DSF_FOOTER, '0');			// The contents property while the checksum is made

		/** @brief Where a DSF has the checksum of its own contents, or npos. */
		size_t FindContentsChecksum(const std::string_view dsf)
		{
			const std::string key = std::string(TERRAIN_CONTENTS_PROPERTY) + '\0';
			const size_t at = dsf.find(key);
			if (at == std::string_view::npos || dsf.size() - at < key.size() + NO_CHECKSUM.size() + 1 + DSF_FOOTER || dsf[at + key.size() + NO_CHECKSUM.size()] != '\0')
				return std::string_view::npos;
			return at + key.size();
		}

		std::string ToHex(const std::array<uint8_t, DSF_FOOTER> &digest)
		{
			constexpr std::string_view DIGITS = "0123456789abcdef";
			std::string text;
			for (const uint8_t byte : digest)
				text += { DIGITS[byte >> 4], DIGITS[byte & 15] };
			return text;
		}

		/** @brief Writes the checksum of a DSF's contents into it, when it has the property for that, and renews its footer. */
		void SealContents(std::vector<uint8_t> &dsf)
		{
			const size_t at = FindContentsChecksum({ reinterpret_cast<const char *>(dsf.data()), dsf.size() });
			if (at == std::string_view::npos)
				return;
			std::ranges::copy(ToHex(XPlane::Md5(dsf.data(), dsf.size() - DSF_FOOTER)), dsf.begin() + static_cast<std::ptrdiff_t>(at));
			std::ranges::copy(XPlane::Md5(dsf.data(), dsf.size() - DSF_FOOTER), dsf.end() - static_cast<std::ptrdiff_t>(DSF_FOOTER));
		}

		/** @brief Whether a DSF still has the contents it was sealed with. */
		bool HasSealedContents(const fs::path &file)
		{
			std::string dsf;
			if (!VFS::ReadFile(file, dsf))
				return false;
			const size_t at = FindContentsChecksum(dsf);
			if (at == std::string::npos)
				return false;
			const std::string checksum = dsf.substr(at, NO_CHECKSUM.size());
			dsf.replace(at, NO_CHECKSUM.size(), NO_CHECKSUM);
			return checksum == ToHex(XPlane::Md5(reinterpret_cast<const uint8_t *>(dsf.data()), dsf.size() - DSF_FOOTER));
		}

		void RemoveContentsChecksum(XPlane::DsfFile &tile)
		{
			std::erase_if(tile.properties, [](const std::pair<std::string, std::string> &property) { return property.first == TERRAIN_CONTENTS_PROPERTY; });
		}

		/** @brief Whether the project exported a tile last. Another program may have changed it since. */
		bool NamesProject(const fs::path &tileFile, const std::string &project)
		{
			XPlane::DsfFile properties;
			return !project.empty() && XPlane::ReadTileProperties(tileFile, properties) && XPlane::GetTerrainProject(properties) == project;
		}

		/** @brief True for a tile that is as the project has exported it, so it can make it again. */
		bool IsExportOf(const fs::path &tileFile, const std::string &project)
		{
			return NamesProject(tileFile, project) && HasSealedContents(tileFile);
		}

		struct ArtCopy
		{
			fs::path from;
			fs::path to;
			uint64_t bytes = 0;
		};

		/** @brief True when a file, or the .dds / .png twin X-Plane loads in a texture's place, is there. */
		bool IsArtThere(const fs::path &path)
		{
			if (VFS::IsFile(path))
				return true;
			const std::string extension = XPlane::ToLower(VFS::ToUtf8(path.extension()));
			const bool png = extension == ".png";
			return (png || extension == ".dds") && VFS::IsFile(fs::path(path).replace_extension(png ? ".dds" : ".png"));
		}

		/** @brief The art the tile takes from its own pack's folder, and what is missing or can't come along. */
		bool FindPackArt(const XPlane::DsfFile &tile, const VFS::FileSystem &vfs, const fs::path &sourcePack, const fs::path &packFolder, const MeshPackOptions &options,
			std::vector<std::string> &files, std::vector<std::string> &warnings)
		{
			std::set<std::string> seen;
			std::vector<std::string> outside, missing;
			for (const std::vector<std::string> *definitions :
				 { &tile.terrainDefinitions, &tile.objectDefinitions, &tile.polygonDefinitions, &tile.networkDefinitions })
			{
				for (const std::string &definition : *definitions)
				{
					if (IsCancelled(options))
						return false;
					if (definition.empty() || definition == WATER || (options.isLibraryPath && options.isLibraryPath(definition)))
						continue;
					CollectArt(vfs, SOURCE, definition, seen, files, &outside);
					bool escaped = false;
					const std::string normalized = VFS::NormalizeRelative(definition, &escaped);
					if (options.isLibraryPath && !escaped && !vfs.Exists(VFS::MakeVirtualPath(SOURCE, normalized)))
						missing.push_back(definition);
				}
			}

			// What the new pack can't find first, then what it finds as long as the folder beside it stays
			std::vector<std::string> lost, beside;
			for (const std::string &file : outside)
			{
				const fs::path there = (packFolder / VFS::FromUtf8(file)).lexically_normal();
				if (IsArtThere(there))
					beside.push_back(VFS::ToUtf8(there) + " is outside of " + VFS::ToUtf8(sourcePack) + " and wasn't copied: the new pack needs it where it is");
				else
					lost.push_back(file + " is outside of " + VFS::ToUtf8(sourcePack) + " and wasn't copied: X-Plane won't find it from the new pack");
			}
			for (const std::string &definition : missing)
				lost.push_back(definition + " is in no library and not in " + VFS::ToUtf8(sourcePack) + ": X-Plane can't load it from either pack");
			lost.insert(lost.end(), beside.begin(), beside.end());
			constexpr size_t SHOWN = 20;
			const size_t shown = std::min(lost.size(), SHOWN);
			warnings.insert(warnings.end(), lost.begin(), lost.begin() + static_cast<std::ptrdiff_t>(shown));
			if (lost.size() > shown)
				warnings.push_back(std::to_string(lost.size() - shown) + " more art files the same way");
			return true;
		}
	}

	namespace
	{
		bool Export(const XPlane::DsfFile &tile, const XPlane::DsfMatch match, const fs::path &sourceFile, const fs::path &folder, const MeshPackOptions &options,
			MeshPackReport &report, std::string *error)
		{
			report = MeshPackReport();
			MeshPackReport made;	// Handed over at the end: what a failed export wrote is taken back
			const fs::path packFolder = VFS::NormalizeFolder(folder);
			if (packFolder.empty())
				return Fail(error, "Choose the folder of the new scenery pack");
			for (const fs::path &guarded : options.protectedFolders)
			{
				if (!guarded.empty() && VFS::IsInside(packFolder, guarded))
					return Fail(error, VFS::ToUtf8(packFolder) + " belongs to X-Plane itself: export into Custom Scenery or another folder");
			}
			const fs::path sourcePack = XPlane::GetTilePack(sourceFile);
			if (sourcePack.empty())
				return Fail(error, VFS::ToUtf8(sourceFile) + " isn't in a scenery pack's Earth nav data folder");
			if (VFS::IsInside(packFolder, sourcePack) || VFS::IsInside(sourcePack, packFolder))
				return Fail(error, "The tile comes from " + VFS::ToUtf8(sourcePack) + ": export into another folder, not over its source");
			if (tile.IsOverlay())
				return Fail(error, VFS::ToUtf8(sourceFile) + " is an overlay: it has no terrain of its own");
			if (tile.terrainPatches.empty())
				return Fail(error, VFS::ToUtf8(sourceFile) + " has no terrain");
			if (IsCancelled(options))
				return Fail(error, "Cancelled");	// Between the steps: writing a very large tile takes a second

			// The tile, read back before anything is written: a mesh can't be judged by looking at the file
			std::vector<uint8_t> bytes;
			std::string reason;
			if (!XPlane::WriteDsf(tile, bytes, &reason))
				return Fail(error, "The tile can't be written: " + reason);
			SealContents(bytes);
			if (IsCancelled(options))
				return Fail(error, "Cancelled");
			{
				XPlane::DsfReadOptions whole;
				whole.terrain = true;
				whole.rasters = true;
				const auto readBack = std::make_unique<XPlane::DsfFile>();
				if (!XPlane::ReadDsf(bytes.data(), bytes.size(), *readBack, whole, &reason))
					return Fail(error, "The tile written can't be read back: " + reason);
				if (!readBack->leftOut.empty())
					return Fail(error, "The tile written doesn't read back whole: " + readBack->leftOut.front());
				for (auto &[key, value] : readBack->properties)
				{
					if (key == TERRAIN_CONTENTS_PROPERTY)
						value = NO_CHECKSUM;		// As in the tile, which can't know it
				}
				if (IsCancelled(options))
					return Fail(error, "Cancelled");
				if (const std::string difference = XPlane::FindDsfDifference(tile, *readBack, match); !difference.empty())
					return Fail(error, "The tile written isn't the same: " + difference);
			}

			VFS::FileSystem vfs;
			if (!vfs.Mount(SOURCE, sourcePack, true, error))
				return false;
			std::vector<std::string> art;
			if (!FindPackArt(tile, vfs, sourcePack, packFolder, options, art, made.warnings))
				return Fail(error, "Cancelled");

			// What is there already, before the first file goes in
			const auto conflict = [&](const fs::path &path)
			{
				return Fail(error, VFS::ToUtf8(path) + " is there already with other contents: remove it, or export into another folder");
			};
			const auto tileConflict = [&](const fs::path &path)
			{
				if (!NamesProject(path, options.project))
					return conflict(path);
				return Fail(error, VFS::ToUtf8(path) + " was changed by another program since the project exported it: remove it, or export into another folder");
			};
			const fs::path tileFile = VFS::ResolveCase(XPlane::GetDsfTilePath(packFolder, (tile.south + tile.north) * 0.5, (tile.west + tile.east) * 0.5));
			std::error_code ec;
			const bool tileThere = IsTaken(tileFile) && HasSameContents(tileFile, bytes);
			if (IsTaken(tileFile) && !tileThere && !IsExportOf(tileFile, options.project))
				return tileConflict(tileFile);
			std::vector<ArtCopy> copies;
			uint64_t needed = tileThere ? 0 : bytes.size();
			for (const std::string &file : art)
			{
				if (IsCancelled(options))
					return Fail(error, "Cancelled");
				const std::optional<fs::path> from = vfs.Find(VFS::MakeVirtualPath(SOURCE, file));
				if (!from)
					return Fail(error, file + " was there a moment ago and is gone from " + VFS::ToUtf8(sourcePack));
				const fs::path to = VFS::ResolveCase(packFolder / VFS::FromUtf8(file));
				if (IsTaken(to))
				{
					if (!HasSameContents(*from, to))
						return conflict(to);
					continue;
				}
				const uint64_t size = fs::file_size(*from, ec);
				if (ec)
					return Fail(error, "Could not read " + VFS::ToUtf8(*from) + ": " + ec.message());
				copies.push_back({ *from, to, size });
				needed += size;
			}

			Rollback rollback(error);
			if (!rollback.MakeFolders(tileFile.parent_path(), error))
				return false;
			if (const fs::space_info space = fs::space(tileFile.parent_path(), ec); !ec && space.available < needed)
			{
				constexpr uint64_t MEGABYTE = 1024 * 1024;
				return Fail(error, "The pack needs " + std::to_string(needed / MEGABYTE + 1) + " MB and only " + std::to_string(space.available / MEGABYTE) + " MB are free on that disk");
			}
			for (const ArtCopy &copy : copies)
			{
				if (IsCancelled(options))
					return Fail(error, "Cancelled");
				if (!rollback.MakeFolders(copy.to.parent_path(), error))
					return false;
				if (IsTaken(copy.to))
				{
					// Put there since the check, by another export into the same pack
					if (!HasSameContents(copy.from, copy.to))
						return conflict(copy.to);
					continue;
				}
				if (!VFS::CopyRegularFile(copy.from, copy.to, false, error))
					return false;
				rollback.Add(copy.to);
				made.written.push_back(copy.to);
			}
			if (IsCancelled(options))
				return Fail(error, "Cancelled");
			made.replaced = IsTaken(tileFile) && !HasSameContents(tileFile, bytes);
			if (made.replaced && !IsExportOf(tileFile, options.project))
				return tileConflict(tileFile);
			if (made.replaced || !IsTaken(tileFile))
			{
				// Last: X-Plane never finds the tile without its art, and nothing after it can fail and need the old one back
				if (!VFS::WriteFileAtomic(tileFile, std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size()), error))
					return false;
				made.written.push_back(tileFile);
			}
			rollback.Keep();

			made.source = sourceFile;
			made.tile = tileFile;
			made.tileBytes = bytes.size();
			made.patches = tile.terrainPatches.size();
			for (const XPlane::DsfTerrainPatch &patch : tile.terrainPatches)
				made.triangles += patch.indices.size() / 3;
			made.rasters = tile.rasters.size();
			made.objects = tile.objects.size();
			made.polygons = tile.polygons.size();
			made.roads = tile.roads.size();
			made.art = art.size();
			report = std::move(made);
			return true;
		}
	}

	namespace
	{
		/** @brief The terrain X-Plane would draw for a tile without the project's own exports. @param missing No pack has any. */
		bool FindSourceTile(const std::vector<XPlane::LibraryPackage> &packages, const int latitude, const int longitude, const fs::path &packFolder, const MeshPackOptions &options,
			fs::path &source, std::string *error, bool &missing)
		{
			missing = false;
			std::vector<fs::path> except = { VFS::NormalizeFolder(packFolder) };
			for (;;)
			{
				if (IsCancelled(options))
					return Fail(error, "Cancelled");
				if (!XPlane::FindBaseMesh(packages, latitude, longitude, except, source, error, &missing))
					return false;
				XPlane::DsfFile properties;
				if (!XPlane::ReadTileProperties(source, properties, error))
					return false;
				if (!XPlane::HasTerrainOfProject(properties, options.project))
					return true;
				except.push_back(XPlane::GetTilePack(source));	// The edits are in it already
			}
		}

		/** @brief The shore on the edges of the tiles around one that the edits reach as well. */
		bool ReadNeighborShore(const std::vector<XPlane::LibraryPackage> &packages, const int latitude, const int longitude, const XPlane::TerrainHeightStack &heights,
			const fs::path &packFolder, const MeshPackOptions &options, XPlane::TerrainShore &shore, std::string *error)
		{
			double west = 0.0, south = 0.0, east = 0.0, north = 0.0;
			if (!heights.GetBounds(west, south, east, north))
				return true;
			for (const auto &[nextLatitude, nextLongitude] : heights.GetTiles())
			{
				const int aside = std::abs(nextLongitude - longitude);
				if ((nextLatitude == latitude && nextLongitude == longitude) || std::abs(nextLatitude - latitude) > 1 || (aside > 1 && aside != 359))
					continue;
				fs::path source;
				bool missing = false;
				if (!FindSourceTile(packages, nextLatitude, nextLongitude, packFolder, options, source, error, missing))
				{
					if (missing)
						continue;			// All sea, which X-Plane has at sea level: no corners to meet
					return false;
				}
				XPlane::DsfReadOptions edges;
				edges.terrain = true;
				edges.overlays = false;
				edges.areaWest = west;
				edges.areaSouth = south;
				edges.areaEast = east;
				edges.areaNorth = north;
				const auto tile = std::make_unique<XPlane::DsfFile>();
				std::string reason;
				if (!XPlane::LoadDsf(source, *tile, edges, &reason))
					return Fail(error, VFS::ToUtf8(source) + " can't be read: " + reason);
				XPlane::AddTerrainBorderShore(*tile, shore);
			}
			return true;
		}
	}

	bool ExportMeshPack(const XPlane::DsfFile &tile, const fs::path &sourceFile, const fs::path &packFolder, const MeshPackOptions &options, MeshPackReport &report,
		std::string *error)
	{
		return Export(tile, XPlane::DsfMatch::Written, sourceFile, packFolder, options, report, error);
	}

	bool ExportEditedTile(const std::vector<XPlane::LibraryPackage> &packages, const int latitude, const int longitude, const XPlane::TerrainHeightStack &heights,
		const fs::path &packFolder, const MeshPackOptions &options, MeshPackReport &report, std::string *error)
	{
		report = MeshPackReport();
		if (options.project.empty())
			return Fail(error, "The project has no id to name in the tile");
		fs::path source;
		bool missing = false;
		if (!FindSourceTile(packages, latitude, longitude, packFolder, options, source, error, missing))
		{
			report.missing = missing;
			return false;
		}
		XPlane::TerrainShore neighborShore;
		if (!ReadNeighborShore(packages, latitude, longitude, heights, packFolder, options, neighborShore, error))
			return false;

		XPlane::DsfReadOptions whole;
		whole.terrain = true;
		whole.rasters = true;
		const auto tile = std::make_unique<XPlane::DsfFile>();
		std::string reason;
		if (!XPlane::LoadDsf(source, *tile, whole, &reason))
			return Fail(error, VFS::ToUtf8(source) + " can't be read: " + reason);
		if (IsCancelled(options))
			return Fail(error, "Cancelled");
		const XPlane::TerrainHeightsReport changed = XPlane::ApplyTerrainHeights(*tile, heights, neighborShore);
		XPlane::SetTerrainProject(*tile, options.project);
		RemoveContentsChecksum(*tile);
		tile->properties.emplace_back(TERRAIN_CONTENTS_PROPERTY, NO_CHECKSUM);
		if (!Export(*tile, XPlane::DsfMatch::Written, source, packFolder, options, report, error))
			return false;
		report.heights = changed;
		return true;
	}

	std::vector<std::pair<int, int>> FindExportedTiles(const fs::path &packFolder, const std::string &project)
	{
		std::vector<std::pair<int, int>> tiles;
		std::error_code ec;
		const fs::path navData = VFS::ResolveCase(VFS::NormalizeFolder(packFolder) / "Earth nav data");
		for (fs::recursive_directory_iterator it(navData, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
		{
			// "+40-130/+47-123.dsf": south, then west
			const std::string name = XPlane::ToLower(VFS::ToUtf8(it->path().filename()));
			int south = 0, west = 0, length = 0;
			if (name.size() != 11 || std::sscanf(name.c_str(), "%3d%4d.dsf%n", &south, &west, &length) != 2 || length != 11 || !NamesProject(it->path(), project))
				continue;
			if (south >= -90 && south < 90 && west >= -180 && west < 180)
				tiles.emplace_back(south, west);
		}
		std::ranges::sort(tiles);
		tiles.erase(std::ranges::unique(tiles).begin(), tiles.end());
		return tiles;
	}

	bool ExportMeshPack(const fs::path &sourceFile, const fs::path &packFolder, const MeshPackOptions &options, MeshPackReport &report, std::string *error)
	{
		report = MeshPackReport();
		if (IsCancelled(options))
			return Fail(error, "Cancelled");
		XPlane::DsfReadOptions whole;
		whole.terrain = true;
		whole.rasters = true;
		const auto tile = std::make_unique<XPlane::DsfFile>();
		std::string reason;
		if (!XPlane::LoadDsf(sourceFile, *tile, whole, &reason))
			return Fail(error, VFS::ToUtf8(sourceFile) + " can't be read: " + reason);
		RemoveContentsChecksum(*tile);
		return Export(*tile, XPlane::DsfMatch::Same, sourceFile, packFolder, options, report, error);
	}
}

// -------------------------------------------------------
