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
 * xp_base_mesh.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "xp_base_mesh.h"
#include "xp_dsf.h"
#include <SceneryEditorX/filesystem/vfs.h>
#include <algorithm>
#include <optional>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace fs = std::filesystem;

	namespace
	{
		bool Fail(std::string *error, std::string message)
		{
			if (error)
				*error = std::move(message);
			return false;
		}
	}

	std::vector<fs::path> FindTileFiles(const std::vector<LibraryPackage> &packages, const int latitude, const int longitude)
	{
		std::vector<const LibraryPackage *> enabled;
		for (const LibraryPackage &package : packages)
		{
			if (package.enabledInSim && (package.source == PackageSource::CustomScenery || package.source == PackageSource::GlobalScenery))
				enabled.push_back(&package);
		}
		std::ranges::stable_sort(enabled, [](const LibraryPackage *a, const LibraryPackage *b)
		{
			// The demo areas' meshes are a subset of the Global Scenery's
			const bool demoA = a->name.find("Demo Areas") != std::string::npos, demoB = b->name.find("Demo Areas") != std::string::npos;
			if (demoA != demoB)
				return !demoA;
			return a->priority < b->priority;
		});

		std::vector<fs::path> files;
		for (const LibraryPackage *package : enabled)
		{
			if (std::optional<fs::path> found = VFS::FindCaseInsensitive(GetDsfTilePath(package->path, latitude + 0.5, longitude + 0.5)))
				files.push_back(std::move(*found));
		}
		return files;
	}

	bool ReadIsOverlay(const fs::path &file, bool &overlay, std::string *error)
	{
		DsfReadOptions options;
		options.overlays = false;
		DsfFile dsf;
		if (!LoadDsf(file, dsf, options, error))
			return false;
		overlay = dsf.IsOverlay();
		return true;
	}

	fs::path GetTilePack(const fs::path &tileFile)
	{
		const fs::path navData = tileFile.parent_path().parent_path();
		if (navData.empty() || VFS::PathKey(navData) != VFS::PathKey(navData.parent_path() / "Earth nav data"))
		{
			// A disk that tells upper and lower case apart may still spell it in its own way
			std::string name = VFS::ToUtf8(navData.filename());
			std::ranges::transform(name, name.begin(), [](const char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
			if (name != "earth nav data")
				return {};
		}
		return navData.parent_path();
	}

	bool FindBaseMesh(const std::vector<LibraryPackage> &packages, const int latitude, const int longitude, const fs::path &except, fs::path &file, std::string *error)
	{
		for (const fs::path &found : FindTileFiles(packages, latitude, longitude))
		{
			if (!except.empty() && VFS::IsInside(found, except))
				continue;
			bool overlay = false;
			std::string reason;
			if (!ReadIsOverlay(found, overlay, &reason))
				return Fail(error, "Can't tell which terrain X-Plane draws: " + VFS::ToUtf8(found) + " can't be read (" + reason + ")");
			if (overlay)
				continue;
			file = found;
			return true;
		}
		return Fail(error, "No scenery pack has terrain for the tile " + GetDsfTileName(latitude + 0.5, longitude + 0.5));
	}
}

// -------------------------------------------------------
