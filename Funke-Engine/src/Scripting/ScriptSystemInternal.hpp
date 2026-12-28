#pragma once

// Helpers shared by the script scheduling (ScriptSystem.cpp) and the script language hosts. Engine-internal.

#include "Components/Tags.hpp"
#include "Core/Application.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/Scene.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/SceneExecutionContext.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptContext.hpp"

#include <string>
#include <vector>

namespace Funke {

	namespace ScriptSystemInternal {
		template <typename TFunc>
		void ForEachLoadedScene(TFunc&& func)
		{
			Application* app = Application::GetInstance();
			if (!app || !app->GetSceneManager()) {
				return;
			}

			SceneManager::ForeachLoadedScene(std::forward<TFunc>(func));
		}

		inline void RemovePendingFieldValuesForClass(ScriptComponent& scriptComp, const std::string& className)
		{
			if (className.empty() || (scriptComp.PendingFieldValues.empty() && scriptComp.PendingDynamicComponentValues.empty())) {
				return;
			}

			for (const ScriptInstance& instance : scriptComp.Scripts) {
				if (instance.GetClassName() == className) {
					return;
				}
			}

			const std::string prefix = className + ".";
			for (auto it = scriptComp.PendingFieldValues.begin(); it != scriptComp.PendingFieldValues.end(); ) {
				if (it->first.rfind(prefix, 0) == 0) {
					scriptComp.PendingFieldMetadata.erase(it->first);
					it = scriptComp.PendingFieldValues.erase(it);
				}
				else {
					++it;
				}
			}
			scriptComp.PendingDynamicComponentValues.erase(className);
		}

		struct ScriptSceneScope {
			explicit ScriptSceneScope(Scene& scene)
				: ExecutionScope(scene)
				, Previous(ScriptContext::GetScene())
			{
				ScriptContext::SetScene(&scene);
			}

			~ScriptSceneScope()
			{
				ScriptContext::SetScene(Previous);
			}

			SceneExecutionScope ExecutionScope;
			Scene* Previous = nullptr;
		};

		inline uint64_t ToManagedEntityID(Scene& scene, EntityHandle entity)
		{
			// Prefer persistent UUID so C# `collision.OtherEntity == myCachedEntity` matches across creation paths.
			uint64_t entityID = static_cast<uint64_t>(static_cast<uint32_t>(entity));
			if (scene.IsValid(entity)) {
				const uint64_t persistentID = scene.GetEntityPersistentID(entity);
				if (persistentID != 0) {
					entityID = persistentID;
				}
			}
			return entityID;
		}

		// Snapshot before user callbacks run — callbacks can invalidate the EnTT view.
		inline std::vector<EntityHandle> CollectScriptEntities(Scene& scene)
		{
			FUNKE_PROFILE_SCOPE("Scripts.Snapshot");
			std::vector<EntityHandle> result;
			auto view = scene.GetRegistry().view<ScriptComponent>(entt::exclude<DisabledTag>);
			result.reserve(view.size_hint());
			FUNKE_PROFILE_VALUE("Scripts.SnapshotAllocations", view.size_hint() ? 1.0f : 0.0f);
			FUNKE_PROFILE_VALUE("Scripts.SnapshotBytes", float(result.capacity() * sizeof(EntityHandle)));
			for (auto entity : view) {
				result.push_back(entity);
			}
			return result;
		}

		// True for an entry that only lists a C# IComponent in the Inspector (seeded for every entity that gets one,
		// e.g. thousands of pooled swarm entities): no host can ever create an instance for it.
		inline bool IsDataComponentEntry(ScriptInstance& script)
		{
			if (script.HasAnyInstance()) return false;
			int8_t cached = script.GetDataComponentEntryCache();
			if (cached < 0) {
				const ComponentInfo* info = SceneManager::GetComponentRegistry().FindBySerializedName(script.GetClassName());
				cached = info && info->isDynamic ? 1 : 0;
				script.SetDataComponentEntryCache(cached);
			}
			return cached == 1;
		}

		// ScriptCallback_Update and ScriptCallback_FixedUpdate bits of the walks this entry still needs. A script that
		// has started and overrides neither is left alone until one of its flags changes.
		inline uint32_t GetFrameWork(ScriptInstance& script)
		{
			constexpr uint32_t both = ScriptCallback_Update | ScriptCallback_FixedUpdate;
			if (IsDataComponentEntry(script)) return 0;
			if (RunsOnLanguageHost(script.GetType())) return both;
			const uint32_t wanted = script.GetCallbackMask() & both;
			// The Update walk creates, enables and starts instances.
			if (!script.HasAnyInstance() || !script.HasEnabled() || !script.HasStarted()) return wanted | ScriptCallback_Update;
			return wanted;
		}

		// The entities each per-frame walk has to visit, disabled ones included (callers filter).
		inline void CollectFrameScriptEntities(Scene& scene, std::vector<EntityHandle>& update, std::vector<EntityHandle>& fixedUpdate)
		{
			FUNKE_PROFILE_SCOPE("Scripts.RunnableRebuild");
			update.clear();
			fixedUpdate.clear();
			for (auto [entity, scripts] : scene.GetRegistry().view<ScriptComponent>().each()) {
				uint32_t work = 0;
				for (ScriptInstance& script : scripts.Scripts) work |= GetFrameWork(script);
				if (work & ScriptCallback_Update) update.push_back(entity);
				if (work & ScriptCallback_FixedUpdate) fixedUpdate.push_back(entity);
			}
		}

		// Callbacks can destroy the entity or resize Scripts. Keep only the pool
		// across calls and fetch the component again for each entry.
		template <typename Pool, typename Fn>
		void ForEachScriptInPoolSafe(Pool& pool, EntityHandle entity, Fn&& fn)
		{
			for (size_t i = 0; ; ++i) {
				if (!pool.contains(entity)) {
					return;
				}
				auto& scriptComp = pool.get(entity);
				if (i >= scriptComp.Scripts.size()) {
					return;
				}
				if (!fn(scriptComp, scriptComp.Scripts[i], i)) {
					return;
				}
			}
		}

		template <typename Fn>
		void ForEachScriptOnEntitySafe(Scene& scene, EntityHandle entity, Fn&& fn)
		{
			ForEachScriptInPoolSafe(scene.GetRegistry().storage<ScriptComponent>(), entity, fn);
		}
	}

}
