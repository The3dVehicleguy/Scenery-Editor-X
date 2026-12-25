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
 * traffic_models.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "traffic_models.h"
#include "editor_scene.h"
#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/renderer/gpu_scene.h>
#include <SceneryEditorX/xplane/xp_library_manager.h>
#include <SceneryEditorX/xplane/xp_scene.h>

// -------------------------------------------------------

namespace SceneryEditorX::TrafficModels
{
	using namespace XPlane;

	namespace
	{
		constexpr const char *LOG_TAG = "Traffic";
		constexpr float DEGREES = 0.017453292519943295f;
		constexpr size_t SPARES = 8;			// Models of each kind kept ready for the next aircraft, or a quarter of those shown
		constexpr size_t LIVERY_SPARES = 2;		// ... of each livery: an airport may have dozens, each with textures of its own

		/** @brief A placed model, and who it shows. */
		struct Model
		{
			uint64_t root = 0;
			std::string object;			// Its library path
			uint32_t aircraft = 0;		// 0: nobody, hidden
			bool loaded = false;		// It has been in the scene
		};

		struct State
		{
			uint64_t root = 0;
			std::vector<Model> models;
			std::map<std::string, std::string> objects;		// Library path by type, operation and airline, "" when the library has none
			std::set<std::string> liveries;					// Those of them in an airline's colors
			std::set<std::string> broken;					// Objects that couldn't be loaded
			uint64_t libraryGeneration = 0;
			std::vector<AircraftUse> stocked;				// What Show() was told may come when models were last added
		};

		State &S()
		{
			static State state;
			return state;
		}

		/** @brief The first library object that shows an aircraft, "" for none. */
		const std::string &FindObject(State &s, const AircraftType &type, const std::string &operation, const std::string &airline)
		{
			const std::string key = std::to_string(static_cast<int>(type.kind)) + "," + std::to_string(type.widthClass) + "," + operation + "," + airline;
			const auto [known, added] = s.objects.try_emplace(key);
			if (added)
			{
				for (const std::string &object : GetAircraftObjects(type, operation, airline))
				{
					if (s.broken.contains(object) || LibraryManager::Resolve(object).empty())
						continue;
					known->second = object;
					if (!airline.empty() && object.ends_with("_" + airline + ".obj"))
						s.liveries.insert(object);
					break;
				}
			}
			return known->second;
		}

		XPlaneObjectComponent *GetObject(const Model &model)
		{
			return EditorScene::TryGet<XPlaneObjectComponent>(EditorScene::FindHandle(model.root));
		}

		void SetVisible(const Model &model, const bool visible)
		{
			if (XPlaneObjectComponent *object = GetObject(model))
				object->visible = visible;
		}

		/** @brief Places another model of an object, hidden and for nobody yet, false when it can't be. */
		bool Add(State &s, const std::string &object)
		{
			SceneObjects::PlaceOptions options;
			options.virtualPath = object;
			options.frameCamera = false;
			options.onTerrain = false;		// It moves: nothing of it is draped
			std::string error;
			const uint64_t id = SceneObjects::Place(LibraryManager::Resolve(object), options, &error);
			Entity entity = Scene::TryGetEntityWithUUID(UUID(id));
			const Entity root = Scene::TryGetEntityWithUUID(UUID(s.root));
			if (id == 0 || !entity || !root)
			{
				EDITOR_WARN_TAG(LOG_TAG, "Could not show an aircraft as {}: {}", object, error);
				s.broken.insert(object);
				s.objects.clear();
				return false;
			}
			entity.SetParent(root);
			s.models.push_back({ id, object, 0, false });
			SetVisible(s.models.back(), false);
			return true;
		}

		/** @brief Adds models until every kind that is shown or may come has its spares. */
		void Stock(State &s, const std::map<std::string, size_t> &wanted, const std::vector<AircraftUse> &possible)
		{
			std::map<std::string, size_t> objects = wanted;
			for (const AircraftUse &use : possible)
			{
				if (const std::string object = FindObject(s, use.type, use.operation, use.airline); !object.empty())
					objects.try_emplace(object, 0);
			}
			for (const auto &[object, shown] : objects)
			{
				size_t models = static_cast<size_t>(std::count_if(s.models.begin(), s.models.end(), [&](const Model &model) { return model.object == object; }));
				while (models < shown + std::max(s.liveries.contains(object) ? LIVERY_SPARES : SPARES, shown / 4) && Add(s, object))
					++models;
			}
			s.stocked = possible;
		}
	}

	void Show(const std::vector<Aircraft> &aircraft, const std::vector<AircraftUse> &possible)
	{
		State &s = S();
		if (s.root != 0 && EditorScene::FindHandle(s.root) == entt::null)
			s = {};		// The scene went, and the models with it
		if (s.libraryGeneration != LibraryManager::GetGeneration())
		{
			s.libraryGeneration = LibraryManager::GetGeneration();
			s.objects.clear();
			s.broken.clear();
			s.stocked.clear();
		}
		if (aircraft.empty() && possible.empty() && s.root == 0)
			return;
		if (s.root == 0)
			s.root = EditorScene::CreateEmpty("Traffic");

		// A model whose object failed to load took itself out of the scene
		std::erase_if(s.models, [&](Model &model)
		{
			const XPlaneObjectComponent *object = GetObject(model);
			model.loaded = model.loaded || (object && object->loaded);
			if (object)
				return false;
			if (!model.loaded)
			{
				s.broken.insert(model.object);
				s.objects.clear();
			}
			return true;
		});

		std::map<uint32_t, std::string> objects;	// What each aircraft is shown as
		std::map<std::string, size_t> wanted;		// Aircraft to show, by object
		for (const Aircraft &one : aircraft)
		{
			const std::string &object = FindObject(s, one.type, one.operation, one.airline);
			objects[one.id] = object;
			if (!object.empty())
				++wanted[object];
		}

		// Who is gone leaves its model to the next one, and so does who is another one now: a new run counts from 1 again
		for (Model &model : s.models)
		{
			if (model.aircraft == 0)
				continue;
			if (const auto shown = objects.find(model.aircraft); shown == objects.end() || shown->second != model.object)
			{
				model.aircraft = 0;
				SetVisible(model, false);
			}
		}

		// Enough for everyone, before any is given out
		const bool enough = std::all_of(wanted.begin(), wanted.end(), [&](const auto &object)
		{
			return static_cast<size_t>(std::count_if(s.models.begin(), s.models.end(), [&](const Model &model) { return model.object == object.first; })) >= object.second;
		});
		if (!enough || (!possible.empty() && s.stocked != possible))
			Stock(s, wanted, possible);

		std::map<uint32_t, size_t> models;
		for (size_t i = 0; i < s.models.size(); ++i)
		{
			if (s.models[i].aircraft != 0)
				models[s.models[i].aircraft] = i;
		}
		for (const Aircraft &one : aircraft)
		{
			Model *model = nullptr;
			if (const auto known = models.find(one.id); known != models.end())
				model = &s.models[known->second];
			else
			{
				const std::string &object = objects[one.id];
				const auto free = std::find_if(s.models.begin(), s.models.end(), [&](const Model &other) { return other.aircraft == 0 && other.object == object; });
				if (free == s.models.end())
					continue;
				model = &*free;
				model->aircraft = one.id;
				SetVisible(*model, true);
			}
			const entt::entity handle = EditorScene::FindHandle(model->root);
			TransformComponent *transform = EditorScene::TryGet<TransformComponent>(handle);
			if (!transform)
				continue;
			const Vec3 position(static_cast<float>(one.position.x), static_cast<float>(one.position.y), static_cast<float>(one.position.z));
			const Vec3 rotation(static_cast<float>(one.pitch) * DEGREES, -static_cast<float>(one.heading) * DEGREES, 0.0f);
			const Vec3 &before = transform->translation, turned = transform->GetRotationEuler();
			if (before.x == position.x && before.y == position.y && before.z == position.z && turned.x == rotation.x && turned.y == rotation.y)
				continue;
			transform->translation = position;
			transform->SetRotationEuler(rotation);
			GpuScene::MarkTransformDirty(handle);
		}
	}

	bool IsDrawn(const uint32_t id)
	{
		const State &s = S();
		const auto model = std::find_if(s.models.begin(), s.models.end(), [&](const Model &other) { return other.aircraft == id; });
		if (model == s.models.end())
			return false;
		const XPlaneObjectComponent *object = GetObject(*model);
		return object && object->loaded;
	}

	std::string GetModel(const uint32_t id)
	{
		const State &s = S();
		const auto model = std::find_if(s.models.begin(), s.models.end(), [&](const Model &other) { return other.aircraft == id; });
		return id == 0 || model == s.models.end() ? std::string() : model->object;
	}

	bool Contains(const uint64_t entity)
	{
		const State &s = S();
		if (s.root == 0 || entity == 0)
			return false;
		uint64_t id = entity;
		for (int depth = 0; depth < 64 && id != 0; ++depth)
		{
			if (id == s.root)
				return true;
			const RelationshipComponent *relationship = EditorScene::TryGet<RelationshipComponent>(EditorScene::FindHandle(id));
			id = relationship ? static_cast<uint64_t>(relationship->pParentHandle) : 0;
		}
		return false;
	}

	uint32_t FindAircraft(const uint64_t entity)
	{
		uint64_t root = 0;
		if (S().models.empty() || !SceneObjects::FindObject(entity, &root))
			return 0;
		const auto model = std::find_if(S().models.begin(), S().models.end(), [&](const Model &other) { return other.root == root; });
		return model == S().models.end() ? 0 : model->aircraft;
	}

	void Clear()
	{
		State &s = S();
		for (const Model &model : s.models)
			EditorScene::Destroy(model.root);
		EditorScene::Destroy(s.root);
		s = {};
	}
}

// -------------------------------------------------------
