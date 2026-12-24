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
 * pack_art.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <SceneryEditorX/filesystem/vfs.h>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::ProjectFile
{
	/**
	 * The art files of a scenery pack: which other files an object, facade, polygon or terrain type names beside itself,
	 * so an export copies a piece of art with everything it needs. Standard library only.
	 */

	/**
	 * @brief Files a text art asset names, relative to its own folder or as library paths: textures, decals and weather
	 * masks, a terrain type's (.ter) borders and composites, the textures of a decal library (.dcl) or particle system
	 * (.pss), and the art an .agp / .str / .fac places. One for each row that names a file.
	 * @param path The asset's path or name, for its type.
	 */
	std::vector<std::string> FindArtReferences(std::string_view path, const std::string &text);

	/**
	 * @brief Lists a piece of art and everything it names (and those name, a few levels deep) that a pack has.
	 * A .png brings its .dds twin along and the other way round: X-Plane loads either.
	 * @param mount The pack's mount in @p vfs.
	 * @param relative The art's path in the pack.
	 * @param seen Lower-case paths already looked at, over several calls: each file is listed once.
	 * @param files Receives the pack-relative paths of the files that exist, the asset before what it names.
	 * @param outside Receives the files outside of the pack, when given, each once and relative to the pack ("../Other Pack/a.png").
	 */
	void CollectArt(const VFS::FileSystem &vfs, std::string_view mount, const std::string &relative, std::set<std::string> &seen, std::vector<std::string> &files,
		std::vector<std::string> *outside = nullptr);
}

// -------------------------------------------------------
