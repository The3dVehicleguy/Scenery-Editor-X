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
 * lighting_stage.cpp
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#include "lighting_stage.h"
#include "editor_scene.h"
#include <vector>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/renderer/vulkan/enums.h>
#include <SceneryEditorX/scene/components/renderable.h>
#include <SceneryEditorX/scene/entity.h>
#include <SceneryEditorX/scene/material.h>
#include <SceneryEditorX/scene/mesh.h>
#include <SceneryEditorX/scene/scene.h>
#include <SceneryEditorX/xplane/xp_scene.h>

// -------------------------------------------------------

namespace SceneryEditorX::LightingStage
{
	namespace
	{
		constexpr const char *LOG_TAG = "Lighting";
		constexpr float GROUND_HALF_SIZE = 200.0f;	// A 400 m square: past what spill reaches (lights.txt reaches stop at 400 m)
		constexpr float GROUND_HEIGHT = -0.02f;		// Under the y = 0 grid, so its lines stay on top
		constexpr float GROUND_GREY = 0.35f;		// Neutral concrete-ish albedo: shows spill color without tinting it

		struct State
		{
			uint64_t root = 0;
			uint64_t object = 0;
			uint64_t ground = 0;
			Ref<Mesh> groundMesh;
			Ref<MaterialAsset> groundMaterial;
			bool groundVisible = true;
		};

		State &S()
		{
			static State state;
			return state;
		}

		bool Alive(const uint64_t id)
		{
			return id != 0 && Scene::TryGetEntityWithUUID(UUID(id));
		}

		uint64_t CreateGround(const uint64_t root)
		{
			State &s = S();
			if (!s.groundMaterial)
			{
				s.groundMaterial = CreateRef<MaterialAsset>();
				s.groundMaterial->SetName("Lighting Editor ground");
				s.groundMaterial->SetProperty(MaterialClass::ColorR, GROUND_GREY);
				s.groundMaterial->SetProperty(MaterialClass::ColorG, GROUND_GREY);
				s.groundMaterial->SetProperty(MaterialClass::ColorB, GROUND_GREY);
				s.groundMaterial->SetProperty(MaterialClass::ColorA, 1.0f);
				s.groundMaterial->SetProperty(MaterialClass::TextureTilingX, 1.0f);
				s.groundMaterial->SetProperty(MaterialClass::TextureTilingY, 1.0f);
				s.groundMaterial->SetProperty(MaterialClass::Roughness, 0.9f);
				s.groundMaterial->SetProperty(MaterialClass::Metalness, 0.0f);
				s.groundMaterial->SetProperty(MaterialClass::Normal, 0.0f);
				s.groundMaterial->SetProperty(MaterialProperty::CullMode, static_cast<float>(CullMode::None));
			}
			uint32_t subMesh = 0;
			if (!s.groundMesh)
			{
				const float h = GROUND_HALF_SIZE;
				std::vector<Vertex_PosTexNorTan> vertices = {
					Vertex_PosTexNorTan(Vec3(-h, GROUND_HEIGHT, -h), Vec2(0.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f)),
					Vertex_PosTexNorTan(Vec3(h, GROUND_HEIGHT, -h), Vec2(1.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f)),
					Vertex_PosTexNorTan(Vec3(h, GROUND_HEIGHT, h), Vec2(1.0f, 1.0f), Vec3(0.0f, 1.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f)),
					Vertex_PosTexNorTan(Vec3(-h, GROUND_HEIGHT, h), Vec2(0.0f, 1.0f), Vec3(0.0f, 1.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f)),
				};
				std::vector<uint32_t> indices = { 0, 2, 1, 0, 3, 2 };	// Counter-clockwise seen from above
				s.groundMesh = CreateRef<Mesh>();
				s.groundMesh->SetFlags(0);	// Meters as given: no normalization or generated LODs
				s.groundMesh->SetResourceName("Lighting Editor ground");
				s.groundMesh->AddGeometry(vertices, indices, false, &subMesh);
				s.groundMesh->CreateGpuBuffers();
			}

			const Entity entity = Scene::CreateEntity("Ground");
			if (!entity)
				return 0;
			if (const Entity parent = Scene::TryGetEntityWithUUID(UUID(root)))
			{
				Entity child = entity;
				child.SetParent(parent);
			}
			if (Entity *stored = Scene::GetStoredEntity(entity))
			{
				if (Renderable *renderable = stored->AddComponent<Renderable>())
				{
					renderable->SetMesh(s.groundMesh.Get(), subMesh);
					renderable->SetMaterial(s.groundMaterial);
					renderable->SetFlag(CastsShadows, false);
				}
				stored->SetHidden(!s.groundVisible);
			}
			return EditorScene::GetID(static_cast<entt::entity>(entity));
		}
	}

	bool Create()
	{
		State &s = S();
		if (Alive(s.root))
			return true;
		s.root = EditorScene::CreateEmpty("Lighting Editor");
		if (s.root == 0)
			return false;
		s.object = 0;
		s.ground = CreateGround(s.root);
		SEDX_CORE_INFO_TAG(LOG_TAG, "Lighting Editor stage created");
		return true;
	}

	void Destroy()
	{
		State &s = S();
		for (const uint64_t id : { s.object, s.ground, s.root })
		{
			if (const Entity entity = Scene::TryGetEntityWithUUID(UUID(id)))
				Scene::DestroyEntity(entity);
		}
		s.root = s.object = s.ground = 0;
		s.groundMesh.Reset();
		s.groundMaterial.Reset();
	}

	bool Exists()
	{
		return Alive(S().root);
	}

	uint64_t GetRoot()
	{
		return Alive(S().root) ? S().root : 0;
	}

	uint64_t GetObject()
	{
		return Alive(S().object) ? S().object : 0;
	}

	XPlane::XPlaneObjectComponent *GetObjectComponent()
	{
		const uint64_t object = GetObject();
		if (object == 0)
			return nullptr;
		uint64_t root = 0;
		XPlane::XPlaneObjectComponent *component = XPlane::SceneObjects::FindObject(object, &root);
		return component && root == object ? component : nullptr;
	}

	bool Show(const std::filesystem::path &file, const Ref<XPlane::ObjectAsset> &asset)
	{
		State &s = S();
		if (!asset || !Create())
			return false;
		if (const uint64_t object = GetObject(); object != 0)
			return XPlane::SceneObjects::ReplaceAsset(object, asset);

		XPlane::SceneObjects::PlaceOptions options;
		options.asset = asset;
		options.frameCamera = false;
		options.onTerrain = false;
		options.name = file.filename().string();
		std::string error;
		s.object = XPlane::SceneObjects::Place(file, options, &error);
		if (s.object == 0)
		{
			SEDX_CORE_ERROR_TAG(LOG_TAG, "Could not show '{}': {}", file.string(), error);
			return false;
		}
		// Under the stage root (so the project never adopts it), every LOD drawn: X-Plane may draw lights past their LOD
		Entity object = Scene::TryGetEntityWithUUID(UUID(s.object));
		if (const Entity root = Scene::TryGetEntityWithUUID(UUID(s.root)); object && root)
			object.SetParent(root);
		if (XPlane::XPlaneObjectComponent *component = GetObjectComponent())
			component->lodOverride = -2;
		return true;
	}

	void ClearObject()
	{
		State &s = S();
		if (const Entity entity = Scene::TryGetEntityWithUUID(UUID(s.object)))
			Scene::DestroyEntity(entity);
		s.object = 0;
	}

	void SetGroundVisible(const bool visible)
	{
		State &s = S();
		s.groundVisible = visible;
		if (const Entity entity = Scene::TryGetEntityWithUUID(UUID(s.ground)))
		{
			if (Entity *stored = Scene::GetStoredEntity(entity))
				stored->SetHidden(!visible);
		}
	}

	bool IsGroundVisible()
	{
		return S().groundVisible;
	}
}

// -------------------------------------------------------
