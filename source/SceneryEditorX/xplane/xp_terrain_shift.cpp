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
 * xp_terrain_shift.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "xp_terrain_shift.h"
#include <algorithm>
#include <cmath>
#include <SceneryEditorX/renderer/gpu_scene.h>
#include <SceneryEditorX/scene/components/component_sets.h>
#include <SceneryEditorX/scene/components/renderable.h>
#include <SceneryEditorX/scene/entity.h>
#include <SceneryEditorX/scene/mesh.h>
#include <SceneryEditorX/scene/scene.h>

// Every vertex standing on the terrain is looked up: keep it optimized in MSVC debug builds too
#if defined(_MSC_VER) && !defined(__clang__) && !defined(NDEBUG)
#pragma optimize("gt", on)
#endif

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	TerrainShift::TerrainShift(const TerrainSurface &before, const TerrainSurface &after, const Bounds2 &bounds) :
		m_Before(before), m_After(after), m_Bounds(bounds)
	{
	}

	float TerrainShift::GetRise(const double x, const double z) const
	{
		if (!m_Bounds.valid || x < m_Bounds.minX || x > m_Bounds.maxX || z < m_Bounds.minZ || z > m_Bounds.maxZ)
			return 0.0f;
		float before = 0.0f, after = 0.0f;
		const bool was = m_Before.HeightAt(x, z, before), is = m_After.HeightAt(x, z, after);
		m_OtherCover |= was != is;
		return was && is ? after - before : 0.0f;
	}

	bool TerrainShift::Reaches(const Bounds2 &area) const
	{
		return m_Bounds.valid && area.valid && area.maxX >= m_Bounds.minX && area.minX <= m_Bounds.maxX && area.maxZ >= m_Bounds.minZ && area.minZ <= m_Bounds.maxZ;
	}

	bool TerrainShift::MoveMesh(Mesh &mesh, const std::vector<uint64_t> &entities) const
	{
		if (!m_Bounds.valid || !Scene::GetActive())
			return false;
		std::vector<Vertex_PosTexNorTan> &vertices = mesh.GetVertices();
		std::vector<Renderable *> movedParts;
		for (const uint64_t id : entities)
		{
			const Entity entity = Scene::TryGetEntityWithUUID(UUID(id));
			Entity *stored = entity ? Scene::GetStoredEntity(entity) : nullptr;
			Renderable *renderable = stored ? stored->GetComponent<Renderable>() : nullptr;
			if (!renderable || renderable->GetSubMeshIndex() >= mesh.GetSubMeshCount())
				continue;
			bool moved = false;
			for (const MeshLod &lod : mesh.GetSubMesh(renderable->GetSubMeshIndex()).lods)
			{
				const size_t end = std::min(vertices.size(), static_cast<size_t>(lod.vertex_offset) + lod.vertex_count);
				for (size_t i = lod.vertex_offset; i < end; ++i)
					moved |= MoveVertex(vertices[i]);
			}
			if (moved)
				movedParts.push_back(renderable);
		}
		if (movedParts.empty())
			return false;
		mesh.CreateGpuBuffers();
		for (Renderable *renderable : movedParts)
			renderable->RefreshMesh();
		return true;
	}

	bool TerrainShift::MoveVertex(Vertex_PosTexNorTan &vertex) const
	{
		const double x = vertex.pos[0], z = vertex.pos[2];
		if (x < m_Bounds.minX || x > m_Bounds.maxX || z < m_Bounds.minZ || z > m_Bounds.maxZ)
			return false;
		float before = 0.0f, after = 0.0f, was[3], is[3];
		const bool stood = m_Before.HeightAt(x, z, before, was), stands = m_After.HeightAt(x, z, after, is);
		m_OtherCover |= stood != stands;
		if (!stood || !stands)
			return false;
		const bool followsGround = std::abs(vertex.nor[0] - was[0]) < 1e-3f && std::abs(vertex.nor[1] - was[1]) < 1e-3f && std::abs(vertex.nor[2] - was[2]) < 1e-3f;
		const bool turns = followsGround && (was[0] != is[0] || was[1] != is[1] || was[2] != is[2]);
		if (before == after && !turns)
			return false;
		vertex.pos[1] += after - before;
		if (turns)
			std::copy(is, is + 3, vertex.nor);
		return true;
	}

	bool TerrainShift::MoveEntity(const uint64_t entityId, const double groundX, const double groundZ) const
	{
		const float rise = GetRise(groundX, groundZ);
		Scene *scene = Scene::GetActive();
		if (rise == 0.0f || entityId == 0 || !scene)
			return false;
		entt::registry &registry = scene->GetRegistry();
		const Entity entity = Scene::TryGetEntityWithUUID(UUID(entityId));
		const entt::entity handle = entity ? static_cast<entt::entity>(entity) : entt::null;
		TransformComponent *transform = registry.valid(handle) ? registry.try_get<TransformComponent>(handle) : nullptr;
		if (!transform)
			return false;
		transform->translation.y += rise;
		GpuScene::MarkTransformDirty(handle);
		return true;
	}

	bool TerrainShift::MoveEntity(const uint64_t entityId) const
	{
		Scene *scene = Scene::GetActive();
		const Entity entity = scene ? Scene::TryGetEntityWithUUID(UUID(entityId)) : Entity();
		const entt::entity handle = entity ? static_cast<entt::entity>(entity) : entt::null;
		const TransformComponent *transform = scene && scene->GetRegistry().valid(handle) ? scene->GetRegistry().try_get<TransformComponent>(handle) : nullptr;
		return transform && MoveEntity(entityId, transform->translation.x, transform->translation.z);
	}
}

// -------------------------------------------------------
