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
 * xp_terrain_shift.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_terrain_mesh.h"
#include <cstdint>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX
{
	class Mesh;
	struct Vertex_PosTexNorTan;
}

namespace SceneryEditorX::XPlane
{
	/**
	 * @class TerrainShift
	 * @brief How a height edit moved the ground: the terrain before and after it. Its triangles stay where they are seen from
	 * above, so what was draped, lifted or placed on the old ground only has to rise with it, wherever it was cut along the
	 * terrain's edges, instead of being built again.
	 */
	class TerrainShift
	{
	public:
		/**
		 * @param bounds The local area whose ground moved; everything outside it stays. Both surfaces must outlive the shift.
		 */
		TerrainShift(const TerrainSurface &before, const TerrainSurface &after, const Bounds2 &bounds);

		/** @brief Meters the ground rose at a point of the ground plane; 0 outside the terrain. */
		[[nodiscard]] float GetRise(double x, double z) const;

		/** @brief Whether anything in a local area may have moved. */
		[[nodiscard]] bool Reaches(const Bounds2 &area) const;

		/**
		 * @brief Moves what some entities draw of a mesh with the ground under each vertex, on the GPU too. Normals that were
		 * the old ground's (drapes) become the new ground's.
		 * @param entities Entities at the terrain's origin that draw sub-meshes of the mesh. Others may draw the rest of it.
		 * @return True when something moved.
		 */
		bool MoveMesh(Mesh &mesh, const std::vector<uint64_t> &entities) const;

		/** @brief Moves an entity in the terrain's frame with the ground at a point. @return True when it moved. */
		bool MoveEntity(uint64_t entityId, double groundX, double groundZ) const;

		/** @brief Moves an entity with the ground under it. @return True when it moved. */
		bool MoveEntity(uint64_t entityId) const;

		/**
		 * @brief Whether something moved or asked about so far stands where only one of the two terrains is. Without terrain it
		 * was placed on the flat ground and cut along nothing, so it has to be built again rather than moved.
		 */
		[[nodiscard]] bool HasOtherCover() const { return m_OtherCover; }

	private:
		bool MoveVertex(Vertex_PosTexNorTan &vertex) const;

		const TerrainSurface &m_Before;
		const TerrainSurface &m_After;
		Bounds2 m_Bounds;
		mutable bool m_OtherCover = false;
	};
}

// -------------------------------------------------------
