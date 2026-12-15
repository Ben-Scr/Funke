#include "pch.hpp"
#include "Scripting/ScriptBindingsInternal.hpp"
#include "Scene/ComponentAccess.hpp"
#include "Scripting/StructFieldBytes.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Scripting/ScriptComponentLayout.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/NativeScriptHost.hpp"
#include "Core/Application.hpp"
#include "Scene/SceneExecutionContext.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/Json.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/UUIDComponent.hpp"
#if FUNKE_WITH_2D
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#endif
#include "Components/General/NameComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/Tags.hpp"
#include "Jobs/ParallelFor.hpp"
#include "Profiling/Profiler.hpp"
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace Funke {
	using namespace ScriptBindingDetail;

	static const ComponentInfo* FindComponentByNameUncached(const ComponentRegistry& registry, std::string_view name) {
		// Hash fast path 1: name matches a registered serializedName directly.
		if (const ComponentInfo* hit = registry.FindBySerializedName(name)) {
			return hit;
		}
		// Hash fast path 2: name is "<SerializedName>Component" (C# convention).
		// Trim the suffix without an allocation.
		constexpr std::string_view kComponentSuffix = "Component";
		if (name.size() > kComponentSuffix.size()) {
			const std::string_view tail = name.substr(name.size() - kComponentSuffix.size());
			if (tail == kComponentSuffix) {
				const std::string_view stem = name.substr(0, name.size() - kComponentSuffix.size());
				if (const ComponentInfo* hit = registry.FindBySerializedName(stem)) {
					return hit;
				}
			}
		}

		// Slow path: displayName / normalized-displayName variants. Kept for
		// the rare component whose C# wrapper uses a hand-written name that
		// doesn't match serializedName (legacy / package types).
		const ComponentInfo* found = nullptr;
		registry.ForEachComponentInfo([&](const std::type_index&, const ComponentInfo& info) {
			if (found) return;
			if (info.displayName == name) { found = &info; return; }
			if (!info.displayName.empty()) {
				// Compare against the de-spaced displayName + "Component" without
				// materialising a temporary string: walk both sides character by
				// character, skipping spaces on the displayName side.
				std::size_t i = 0;
				bool match = true;
				for (char c : info.displayName) {
					if (c == ' ') continue;
					if (i >= name.size() || name[i] != c) { match = false; break; }
					++i;
				}
				if (match && (name.size() - i) == kComponentSuffix.size()
					&& name.substr(i) == kComponentSuffix)
				{
					found = &info;
				}
			}
		});
		return found;
	}

	struct ComponentNameHash {
		using is_transparent = void;
		size_t operator()(std::string_view s) const noexcept { return std::hash<std::string_view>{}(s); }
	};

	// C# sends display names ("Transform 2D") that miss the serializedName hash index, so without
	// this memo every component access from a script would fall into the linear slow path.
	const ComponentInfo* ScriptBindingDetail::FindComponentByName(std::string_view name) {
		if (name.empty()) return nullptr;
		const auto& registry = SceneManager::GetComponentRegistry();

		// Thread-local: bindings also run on job-system workers.
		thread_local uint64_t t_Generation = ~0ull;
		thread_local std::unordered_map<std::string, const ComponentInfo*, ComponentNameHash, std::equal_to<>> t_Cache;
		if (t_Generation != registry.GetGeneration()) {
			t_Cache.clear();
			t_Generation = registry.GetGeneration();
		}

		if (const auto it = t_Cache.find(name); it != t_Cache.end()) {
			return it->second;
		}
		const ComponentInfo* info = FindComponentByNameUncached(registry, name);
		if (t_Cache.size() >= 1024) t_Cache.clear(); // bound misses from arbitrary script strings
		t_Cache.emplace(std::string(name), info);
		return info;
	}

	const ComponentInfo* ScriptBindingDetail::FindComponentByName(const char* name) {
		return FindComponentByName(std::string_view(name ? name : ""));
	}

	bool ScriptBindingDetail::HasManagedComponent(Scene& scene, EntityHandle handle, const std::string& className) {
		if (!scene.IsValid(handle) || !scene.HasComponent<ScriptComponent>(handle)) return false;
		auto& component = scene.GetComponent<ScriptComponent>(handle);
		component.MigrateManagedIdentities(ScriptEngine::ResolveManagedTypeName);
		const std::string canonical = ScriptEngine::ResolveManagedTypeName(className);
		return component.HasManagedComponent(canonical.empty() ? className : canonical);
	}

	static bool AddManagedComponent(Scene& scene, EntityHandle handle, const std::string& className) {
		if (!scene.IsValid(handle) || className.empty()) return false;
		if (!scene.HasComponent<ScriptComponent>(handle)) {
			scene.AddComponent<ScriptComponent>(handle);
		}
		auto& scriptComponent = scene.GetComponent<ScriptComponent>(handle);
		scriptComponent.MigrateManagedIdentities(ScriptEngine::ResolveManagedTypeName);
		const std::string canonical = ScriptEngine::ResolveManagedTypeName(className);
		const std::string& identity = canonical.empty() ? className : canonical;
		if (scriptComponent.HasManagedComponent(identity)) return true;
		if (!scriptComponent.AddManagedComponent(identity)) return false;
		scene.MarkDirty();
		return true;
	}

	static bool RemoveManagedComponent(Scene& scene, EntityHandle handle, const std::string& className) {
		if (!scene.IsValid(handle) || !scene.HasComponent<ScriptComponent>(handle)) return false;
		auto& component = scene.GetComponent<ScriptComponent>(handle);
		component.MigrateManagedIdentities(ScriptEngine::ResolveManagedTypeName);
		const std::string canonical = ScriptEngine::ResolveManagedTypeName(className);
		const bool removed = component.RemoveManagedComponent(canonical.empty() ? className : canonical);
		if (removed) scene.MarkDirty();
		return removed;
	}

	static int Funke_Entity_GetManagedComponentFieldsBuffer(uint64_t entityID, const char* componentName, char* outBuffer, int capacity)
	{
		FNK_BINDING_TRY {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			std::string className = componentName ? componentName : "";
			if (const std::string canonical = ScriptEngine::ResolveManagedTypeName(className); !canonical.empty()) className = canonical;
			if (className.empty() || !ResolveEntityReference(entityID, scene, handle)
				|| !scene->HasComponent<ScriptComponent>(handle)) {
				return CopyCStringToBuffer("{}", outBuffer, capacity);
			}

			auto& scriptComponent = scene->GetComponent<ScriptComponent>(handle);
			scriptComponent.MigrateManagedIdentities(ScriptEngine::ResolveManagedTypeName);
			if (!scriptComponent.HasManagedComponent(className)) {
				return CopyCStringToBuffer("{}", outBuffer, capacity);
			}

			Json::Value root = Json::Value::MakeObject();
			const std::string prefix = className + ".";
			for (const auto& [key, value] : scriptComponent.PendingFieldValues) {
				if (key.rfind(prefix, 0) != 0) {
					continue;
				}
				root.AddMember(key.substr(prefix.size()), Json::Value(value));
			}

			const std::string serialized = Json::Stringify(root, false);
			return CopyCStringToBuffer(serialized.c_str(), outBuffer, capacity);
		} FNK_BINDING_CATCH(CopyCStringToBuffer("{}", outBuffer, capacity));
	}

	static int Funke_Entity_GetIsStatic(uint64_t entityID)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;
		return scene->HasComponent<StaticTag>(handle) ? 1 : 0;
	}

	static void Funke_Entity_SetIsStatic(uint64_t entityID, int isStatic)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return;

		const bool shouldBeStatic = isStatic != 0;
		const bool currentlyStatic = scene->HasComponent<StaticTag>(handle);
		if (shouldBeStatic == currentlyStatic) return;

		if (shouldBeStatic) {
			scene->AddComponent<StaticTag>(handle);
		}
		else {
			scene->RemoveComponent<StaticTag>(handle);
		}
		scene->MarkDirty();
	}

	// Authored state only: DisabledTag without InheritedDisabledTag means user-disabled. Ancestor disable doesn't change the authored intent.
	static int Funke_Entity_GetIsEnabled(uint64_t entityID)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;
		// Authored-disabled = DisabledTag without InheritedDisabledTag.
		// Anything else (no tag, or inherited-only tag) is authored-enabled.
		const bool authoredDisabled = scene->HasComponent<DisabledTag>(handle)
			&& !scene->HasComponent<InheritedDisabledTag>(handle);
		return authoredDisabled ? 0 : 1;
	}

	// Runtime flag: false if disabled for ANY reason (authored or inherited). Use this — not GetIsEnabled — to check if entity is actually live this frame.
	static int Funke_Entity_GetIsEnabledInHierarchy(uint64_t entityID)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;
		return scene->HasComponent<DisabledTag>(handle) ? 0 : 1;
	}

	static void Funke_Entity_SetIsEnabled(uint64_t entityID, int isEnabled)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return;

		// Compare authored state: SetIsEnabled(true) on a child with a disabled parent flips authored intent so the next parent re-enable cascade restores it.
		const bool shouldBeEnabled = isEnabled != 0;
		const bool authoredDisabled = scene->HasComponent<DisabledTag>(handle)
			&& !scene->HasComponent<InheritedDisabledTag>(handle);
		const bool currentlyEnabled = !authoredDisabled;
		if (shouldBeEnabled == currentlyEnabled) return;

		scene->GetEntity(handle).SetEnabled(shouldBeEnabled);
		scene->MarkDirty();
	}

	int Funke_Entity_HasComponent(uint64_t entityID, const char* componentName)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;

		const ComponentInfo* info = FindComponentByName(componentName);
		if (info && !info->IsModuleActive()) return 0;
		if (!info || !info->has) return HasManagedComponent(*scene, handle, componentName ? componentName : "") ? 1 : 0;
		if (const auto has = info->has.RegistryCallback()) return has(scene->GetRegistry(), handle) ? 1 : 0;
		return info->has(scene->GetEntity(handle)) ? 1 : 0;
	}

	bool ScriptBindings::AddComponent(const Entity& entity, const ComponentInfo& info)
	{
		if (!entity.IsValid() || !info.add || !info.IsModuleActive()) return false;
		if (!info.isDynamic) {
			const entt::id_type storageHash = info.storageHash;
			if (!SceneManager::GetComponentRegistry().AddWithDependencies(entity, info) || !entity.IsValid()) return false;
			const auto* storage = std::as_const(*entity.GetRegistry()).storage(storageHash);
			return storage != nullptr && storage->contains(entity.GetHandle());
		}
		const uint32_t typeId = info.typeIdU32;
		if (info.has && info.has(entity)) return entity.IsValid();
		if (!entity.IsValid()) return false;
		const ComponentInfo* currentInfo = SceneManager::GetComponentRegistry().GetByTypeId(typeId);
		if (!currentInfo || !currentInfo->add || !currentInfo->IsModuleActive()) return false;
		const std::string serializedName = currentInfo->serializedName;
		currentInfo->add(entity);
		if (!entity.IsValid()) return false;
		Entity mutableEntity = entity;
		if (!entity.HasComponent<ScriptComponent>()) mutableEntity.AddComponent<ScriptComponent>();
		if (!entity.IsValid() || !entity.HasComponent<ScriptComponent>()) return false;
		auto& scripts = mutableEntity.GetComponent<ScriptComponent>();
		if (!scripts.HasScript(serializedName, ScriptType::Managed)) {
			scripts.AddScript(serializedName, ScriptType::Managed);
		}
		currentInfo = SceneManager::GetComponentRegistry().GetByTypeId(typeId);
		return currentInfo != nullptr && currentInfo->has && currentInfo->has(entity);
	}

	bool ScriptBindings::RemoveComponent(const Entity& entity, const ComponentInfo& info, bool notifyManaged)
	{
		if (!entity.IsValid() || !info.remove || !info.IsModuleActive()) return false;
		const uint32_t typeId = info.typeIdU32;
		const ComponentInfo* currentInfo = &info;
		if (const auto has = info.has.RegistryCallback()) {
			if (!has(*entity.GetRegistry(), entity.GetHandle())) return false;
		}
		else if (info.has) {
			if (!info.has(entity) || !entity.IsValid()) return false;
			currentInfo = SceneManager::GetComponentRegistry().GetByTypeId(typeId);
			if (!currentInfo || !currentInfo->remove || !currentInfo->IsModuleActive()) return false;
		}
		const uint64_t entityId = notifyManaged ? entity.GetScene()->GetEntityPersistentID(entity.GetHandle()) : 0;
		if (currentInfo->isDynamic && entity.HasComponent<ScriptComponent>()) {
			auto& scripts = entity.GetComponent<ScriptComponent>();
			for (size_t i = 0; i < scripts.Scripts.size(); ++i) {
				if (scripts.Scripts[i].GetClassName() == currentInfo->serializedName &&
					scripts.Scripts[i].GetType() == ScriptType::Managed) {
					ScriptSystem::RemoveScript(entity, i);
					if (notifyManaged) ScriptEngine::NotifyComponentRemoved(entityId, typeId);
					return true;
				}
			}
		}
		if (const auto remove = currentInfo->remove.RegistryCallback()) remove(*const_cast<entt::registry*>(entity.GetRegistry()), entity.GetHandle());
		else currentInfo->remove(entity);
		if (notifyManaged) ScriptEngine::NotifyComponentRemoved(entityId, typeId);
		return true;
	}

	static bool HasTrustedComponentConstructHooks(Scene& scene, const ComponentInfo& info)
	{
		bool matchingStorage =
			(info.storageHash == entt::type_hash<UUIDComponent>::value() && info.typeId == typeid(UUIDComponent))
			|| (info.storageHash == entt::type_hash<EntityMetaDataComponent>::value() && info.typeId == typeid(EntityMetaDataComponent));
#if FUNKE_WITH_2D
		matchingStorage = matchingStorage
			|| (info.storageHash == entt::type_hash<Transform2DComponent>::value() && info.typeId == typeid(Transform2DComponent))
			|| (info.storageHash == entt::type_hash<SpriteRendererComponent>::value() && info.typeId == typeid(SpriteRendererComponent));
#endif
		return matchingStorage && scene.CanUseParallelEcbComponent(info.storageHash);
	}

	static int Funke_Entity_AddComponentByTypeId(uint64_t entityID, uint32_t typeId)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;
		const auto& components = SceneManager::GetComponentRegistry();
		const ComponentInfo* info = components.GetByTypeId(typeId);
		if (!info || !info->add || !info->IsModuleActive()) return 0;
		const auto has = info->has.RegistryCallback();
		const auto add = info->add.RegistryCallback();
		if (!info->isDynamic && has && add && !info->onAdd && info->dependsOn.empty()
			&& info->has.NativeType() == info->typeId && info->add.NativeType() == info->typeId) {
			auto& registry = scene->GetRegistry();
			const entt::id_type storageHash = info->storageHash;
			const auto present = [&]() {
				const auto* storage = std::as_const(registry).storage(storageHash);
				return storage && storage->contains(handle);
			};
			if (has(registry, handle)) return present() ? 1 : 0;
			// Only known scene hooks may run without an Entity lifetime guard across construction.
			if (!components.FindConflict(registry, handle, *info) && HasTrustedComponentConstructHooks(*scene, *info)) {
				add(registry, handle);
				return registry.valid(handle) && present() ? 1 : 0;
			}
		}
		return ScriptBindings::AddComponent(scene->GetEntity(handle), *info) ? 1 : 0;
	}

	static int Funke_Entity_RemoveComponentByTypeId(uint64_t entityID, uint32_t typeId)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;
		const ComponentInfo* info = SceneManager::GetComponentRegistry().GetByTypeId(typeId);
		if (!info || !info->remove || !info->IsModuleActive()) return 0;
		const auto has = info->has.RegistryCallback();
		const auto remove = info->remove.RegistryCallback();
		if (!info->isDynamic && has && remove) {
			auto& registry = scene->GetRegistry();
			if (!has(registry, handle)) return 0;
			remove(registry, handle);
			return 1;
		}
		return ScriptBindings::RemoveComponent(scene->GetEntity(handle), *info, false) ? 1 : 0;
	}

	static int Funke_Entity_HasComponentByTypeId(uint64_t entityID, uint32_t typeId)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;
		const ComponentInfo* info = SceneManager::GetComponentRegistry().GetByTypeId(typeId);
		if (!info || !info->IsModuleActive() || !info->has) return 0;
		if (const auto has = info->has.RegistryCallback()) return has(scene->GetRegistry(), handle) ? 1 : 0;
		return info->has(scene->GetEntity(handle)) ? 1 : 0;
	}

	int Funke_Entity_AddComponent(uint64_t entityID, const char* componentName)
	{
		FNK_BINDING_TRY {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!ResolveEntityReference(entityID, scene, handle)) return 0;

			const ComponentInfo* info = FindComponentByName(componentName);
			// A physics component compiled out of this build is unavailable, not a managed component of that name.
			// ScriptCore sends the display name ("Rigidbody 2D") or its type identity ("type:Funke.Rigidbody2D") then.
			if (!info && componentName) {
				std::string_view name(componentName);
				if (name.starts_with("type:Funke.")) name.remove_prefix(std::string_view("type:Funke.").size());
				std::string serializedName;
				for (const char c : name) if (c != ' ') serializedName += c;
				if (EngineModules::GetSerializedPhysicsModule(serializedName)) return 0;
			}
			if (!info || !info->add) return AddManagedComponent(*scene, handle, componentName ? componentName : "") ? 1 : 0;

			return ScriptBindings::AddComponent(scene->GetEntity(handle), *info) ? 1 : 0;
		} FNK_BINDING_CATCH(0)
	}

	int Funke_Entity_RemoveComponent(uint64_t entityID, const char* componentName)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;

		const ComponentInfo* info = FindComponentByName(componentName);
		if (!info || !info->remove) return RemoveManagedComponent(*scene, handle, componentName ? componentName : "") ? 1 : 0;

		return ScriptBindings::RemoveComponent(scene->GetEntity(handle), *info) ? 1 : 0;
	}

	// ── Entity_AddScript / HasScript / RemoveScript ─────────────────

	int Funke_Entity_AddScript(uint64_t entityID, const char* className)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;
		if (!className || !*className) return 0;

		if (!scene->HasComponent<ScriptComponent>(handle)) {
			scene->AddComponent<ScriptComponent>(handle);
		}
		const std::string canonical = ScriptEngine::ResolveManagedTypeName(className);
		if (!canonical.empty()) className = canonical.c_str();

		auto& scriptComponent = scene->GetComponent<ScriptComponent>(handle);
		scriptComponent.MigrateManagedIdentities(ScriptEngine::ResolveManagedTypeName);
		if (scriptComponent.HasScript(className, ScriptType::Managed)) {
			return 1;
		}
		if (!scriptComponent.AddScript(className, ScriptType::Managed)) return 0;
		scene->MarkDirty();

		// Synchronous bind + Awake so the returned C# wrapper is already live; without this, AddComponent<MyScript>() would return null until the next ScriptSystem tick.
		ScriptInstance* added = nullptr;
		for (auto& inst : scriptComponent.Scripts) {
			if (inst.GetClassName() == className && inst.GetType() == ScriptType::Managed) {
				added = &inst;
			}
		}
		if (added && !added->HasAnyInstance() && ScriptEngine::ClassExists(className)) {
			added->Bind(handle);
			// CreateScriptInstance derives the entity id from ScriptEngine's current scene. Outside a ScriptSystem
			// pass (GlobalSystem, UI callback) that is null or another scene, which bound the script to a bogus id.
			SceneExecutionScope executionScope(*scene);
			Scene* previousScriptScene = ScriptEngine::GetScene();
			ScriptEngine::SetScene(scene);
			uint32_t gcHandle = 0;
			try {
				gcHandle = ScriptEngine::CreateScriptInstance(className, handle);
				if (gcHandle != 0) {
					added->SetGCHandle(gcHandle);
					ScriptEngine::InvokeAwake(gcHandle);
				}
			}
			catch (...) {
				ScriptEngine::SetScene(previousScriptScene);
				throw;
			}
			ScriptEngine::SetScene(previousScriptScene);
		}
		return 1;
	}

	int Funke_Entity_HasScript(uint64_t entityID, const char* className)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;
		if (!className || !*className) return 0;
		if (!scene->HasComponent<ScriptComponent>(handle)) return 0;
		auto& component = scene->GetComponent<ScriptComponent>(handle);
		component.MigrateManagedIdentities(ScriptEngine::ResolveManagedTypeName);
		const std::string canonical = ScriptEngine::ResolveManagedTypeName(className);
		return component.HasScript(canonical.empty() ? className : canonical) ? 1 : 0;
	}

	int Funke_Entity_RemoveScript(uint64_t entityID, const char* className)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;
		if (!className || !*className) return 0;
		if (!scene->HasComponent<ScriptComponent>(handle)) return 0;

		// Detach the matching slots first, then run teardown. Teardown invokes user code
		// (OnDisable/OnDestroy) that may add or remove scripts on this entity, which would
		// invalidate an iterator into Scripts if it ran mid-loop.
		struct PendingTeardown {
			uint32_t ManagedHandle = 0;
			bool WasEnabled = false;
			NativeScript* NativeInstance = nullptr;
		};
		std::vector<PendingTeardown> teardowns;

		const std::string canonical = ScriptEngine::ResolveManagedTypeName(className);
		if (!canonical.empty()) className = canonical.c_str();

		auto& scriptComponent = scene->GetComponent<ScriptComponent>(handle);
		scriptComponent.MigrateManagedIdentities(ScriptEngine::ResolveManagedTypeName);
		bool removedAny = false;
		for (auto it = scriptComponent.Scripts.begin(); it != scriptComponent.Scripts.end(); ) {
			if (it->GetClassName() == className) {
				PendingTeardown teardown;
				if (it->GetType() == ScriptType::Native && it->HasNativeInstance()) {
					teardown.NativeInstance = it->GetNativePtr();
				}
				if (it->GetType() == ScriptType::Managed && it->HasManagedInstance()) {
					teardown.ManagedHandle = it->GetGCHandle();
					teardown.WasEnabled = it->HasEnabled();
				}
				teardowns.push_back(teardown);
				it = scriptComponent.Scripts.erase(it);
				removedAny = true;
			}
			else {
				++it;
			}
		}

		// Full teardown, matching ScriptSystem's: OnDisable -> OnDestroy -> DestroyScriptInstance.
		// Without DestroyScriptInstance the managed object stayed registered — it kept receiving
		// lifecycle fan-out after being destroyed and was still returned by GetComponent<T>().
		for (const PendingTeardown& teardown : teardowns) {
			if (teardown.NativeInstance) {
				ScriptSystem::GetNativeHost().DestroyInstance(teardown.NativeInstance);
			}
			if (teardown.ManagedHandle != 0) {
				if (teardown.WasEnabled) {
					ScriptEngine::InvokeOnDisable(teardown.ManagedHandle);
				}
				ScriptEngine::InvokeOnDestroy(teardown.ManagedHandle);
				ScriptEngine::DestroyScriptInstance(teardown.ManagedHandle);
			}
		}

		if (removedAny) scene->MarkDirty();
		return removedAny ? 1 : 0;
	}

	// True for the world/local Transform2DComponent. Handing a *writable* raw transform pointer
	// to managed code (a QueryRef row or a single component ref) lets a script move an entity by
	// writing pool memory directly — but a ref-write only flips the component's own m_Dirty bit;
	// unlike the by-handle Transform2D_Set* path it can't reach back and call
	// Scene::MarkTransformDirty. So we trip the hierarchy-dirty gate here, where the pointer is
	// handed out, so TransformHierarchySystem re-derives child world transforms from any moved
	// parent this frame. Without it, moving a parent from C# leaves its children behind.
	bool ScriptBindingDetail::IsTransform2DComponentInfo(const ComponentInfo* info)
	{
#if FUNKE_WITH_2D
		static const std::type_index kTransform2DType(typeid(Transform2DComponent));
		return info && info->typeId == kTransform2DType;
#else
		(void)info;
		return false;
#endif
	}

	// Validity contract: pointer is invalidated by any structural change to the pool; callers must refetch each frame.
	static void* Funke_Entity_GetComponentPtr(uint64_t entityID, const char* componentName)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return nullptr;

		const ComponentInfo* info = FindComponentByName(componentName);
		if (!info || !info->IsModuleActive() || !info->getRaw) return nullptr;

		void* raw = info->getRaw(scene->GetEntity(handle));
		// entt::null marks the gate without adding a per-entity list entry — the hierarchy pass
		// reprocesses every root regardless, so the flag alone is enough and stays allocation-free.
		if (raw && IsTransform2DComponentInfo(info)) scene->MarkTransformDirty(entt::null);
		return raw;
	}

	// Managed side wraps this in `ref readonly`, so skipping the dirty gate is safe and avoids a full hierarchy pass per read.
	static void* Funke_Entity_GetComponentPtrReadOnly(uint64_t entityID, const char* componentName)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return nullptr;

		const ComponentInfo* info = FindComponentByName(componentName);
		if (!info || !info->IsModuleActive() || !info->getRaw) return nullptr;
		return info->getRaw(scene->GetEntity(handle));
	}

	static int Funke_Entity_GetComponentSize(const char* componentName)
	{
		const ComponentInfo* info = FindComponentByName(componentName);
		if (!info) return 0;
		return static_cast<int>(info->rawSize);
	}

	int ScriptBindings::GetComponentLayoutBuffer(const char* name, char* buffer, int capacity)
	{
		const ComponentInfo* info = name ? FindComponentByName(name) : nullptr;
		if (!info) return ScriptInterop::CopyStringToBuffer("", buffer, capacity);
		Json::Value contract = Json::Value::MakeObject();
		contract.AddMember("version", 1);
		contract.AddMember("dynamic", info->isDynamic);
		contract.AddMember("size", static_cast<uint64_t>(info->rawSize));
		auto fields = info->managedFields;
		size_t managedSize = info->managedSize;
		if (fields.empty() && !info->isDynamic) ScriptComponentLayoutAccess::BuiltIn(*info, fields, managedSize);
		contract.AddMember("managedSize", static_cast<uint64_t>(managedSize));
		Json::Value entries = Json::Value::MakeArray();
		for (const auto& field : fields) {
			Json::Value entry = Json::Value::MakeObject();
			entry.AddMember("path", field.Path);
			entry.AddMember("type", field.Type);
			entry.AddMember("offset", static_cast<uint64_t>(field.Offset));
			entry.AddMember("size", static_cast<uint64_t>(field.Size));
			entries.Append(std::move(entry));
		}
		contract.AddMember("fields", std::move(entries));
		return ScriptInterop::CopyStringToBuffer(Json::Stringify(contract), buffer, capacity);
	}

	uint64_t Funke_Entity_Clone(uint64_t sourceEntityID)
	{
		Scene* targetScene = GetScene();
		if (!targetScene) return 0;

		Scene* sourceScene = nullptr;
		EntityHandle sourceHandle = entt::null;
		if (!ResolveEntityReference(sourceEntityID, sourceScene, sourceHandle)) return 0;

		Entity source = sourceScene->GetEntity(sourceHandle);
		Entity clone = targetScene->CloneEntity(source);
		if (!clone.IsValid()) return 0;
		return GetEntityScriptId(*targetScene, clone.GetHandle());
	}

	uint64_t Funke_Entity_InstantiatePrefab(uint64_t prefabGuid)
	{
		Scene* targetScene = GetScene();
		if (!targetScene) return 0;

		const EntityHandle instance = SceneSerializer::InstantiatePrefab(*targetScene, prefabGuid);
		return instance != entt::null ? GetEntityScriptId(*targetScene, instance) : 0;
	}

	// Called by Entity.Instantiate once the clone is parented and placed, so OnAwake sees the spawn position.
	static void Funke_Entity_CreateScriptInstances(uint64_t entityID)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return;
		ScriptSystem::CreateScriptInstancesNow(*scene, handle);
	}

	int Funke_Entity_GetOrigin(uint64_t entityID)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return static_cast<int>(EntityOrigin::Runtime);
		return static_cast<int>(scene->GetEntityOrigin(handle));
	}

	uint64_t Funke_Entity_GetRuntimeID(uint64_t entityID)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;
		return scene->GetRuntimeID(handle);
	}

	uint64_t Funke_Entity_GetSceneGUID(uint64_t entityID)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;
		return static_cast<uint64_t>(scene->GetSceneEntityGUID(handle));
	}

	uint64_t Funke_Entity_GetPrefabGUID(uint64_t entityID)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;
		return static_cast<uint64_t>(scene->GetPrefabGUID(handle));
	}

	static uint64_t Funke_Entity_GetOwningSceneId(uint64_t entityID)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;
		return static_cast<uint64_t>(scene->GetSceneId());
	}

	// ── Dynamic component registration (runtime, reflection-driven) ─────

	static uint32_t Funke_Component_RegisterDynamic(
		const char* displayName,
		const char* serializedName,
		const char* subcategory,
		uint32_t category,
		uint32_t size,
		uint32_t alignment)
	{
		const std::string display = displayName ? displayName : std::string{};
		const std::string serial  = serializedName ? serializedName : display;
		const std::string sub     = subcategory ? subcategory : std::string{ "Custom" };
		const ComponentCategory cat = (category == 1)
			? ComponentCategory::Tag
			: ComponentCategory::Component;
		auto& registry = SceneManager::GetComponentRegistry();
		const uint32_t id = registry.RegisterDynamic(display, serial, sub, cat, size, alignment);
		if (id != 0) {
			const auto query = ScriptEngine::GetCallbacks().GetClassFieldDefs;
			const char* schema = query ? query(("schema:" + serial).c_str()) : nullptr;
			if (schema) registry.SetDynamicProperties(id, BuildDynamicFieldProperties(id, size, schema));
			// Copied before the next query reuses the managed buffer.
			const char* layoutText = query ? query(("layout:" + serial).c_str()) : nullptr;
			const std::string layout = layoutText ? layoutText : "";
			registry.SetDynamicRestoreContract(id, DynamicRestoreContract(size, layout));
		}
		return id;
	}

	static void Funke_Component_UnregisterAllDynamic()
	{
		auto& registry = SceneManager::GetComponentRegistry();
		registry.UnregisterManagedDynamic();
	}

	void ScriptBindingDetail::PopulateEntityBindings(NativeBindings& b) {
		b.Entity_Clone = FNK_GUARDED_BINDING(Funke_Entity_Clone);
		b.Entity_InstantiatePrefab = FNK_GUARDED_BINDING(Funke_Entity_InstantiatePrefab);
		b.Entity_CreateScriptInstances = FNK_GUARDED_BINDING(Funke_Entity_CreateScriptInstances);
		b.Entity_GetOrigin = FNK_GUARDED_BINDING(Funke_Entity_GetOrigin);
		b.Entity_GetRuntimeID = FNK_GUARDED_BINDING(Funke_Entity_GetRuntimeID);
		b.Entity_GetSceneGUID = FNK_GUARDED_BINDING(Funke_Entity_GetSceneGUID);
		b.Entity_GetPrefabGUID = FNK_GUARDED_BINDING(Funke_Entity_GetPrefabGUID);
		b.Entity_HasComponent = FNK_GUARDED_BINDING(Funke_Entity_HasComponent);
		b.Entity_AddComponent = FNK_GUARDED_BINDING(Funke_Entity_AddComponent);
		b.Entity_RemoveComponent = FNK_GUARDED_BINDING(Funke_Entity_RemoveComponent);
		b.Entity_AddComponentByTypeId = FNK_GUARDED_BINDING(Funke_Entity_AddComponentByTypeId);
		b.Entity_RemoveComponentByTypeId = FNK_GUARDED_BINDING(Funke_Entity_RemoveComponentByTypeId);
		b.Entity_HasComponentByTypeId = FNK_GUARDED_BINDING(Funke_Entity_HasComponentByTypeId);
		b.Entity_AddScript = FNK_GUARDED_BINDING(Funke_Entity_AddScript);
		b.Entity_HasScript = FNK_GUARDED_BINDING(Funke_Entity_HasScript);
		b.Entity_RemoveScript = FNK_GUARDED_BINDING(Funke_Entity_RemoveScript);
		// Unbuffered string slots removed: they returned a thread-local pointer that raced across calls. Use *Buffer variants only.
		b.Entity_GetManagedComponentFieldsBuffer = FNK_GUARDED_BINDING(Funke_Entity_GetManagedComponentFieldsBuffer);
		b.Entity_GetIsStatic = FNK_GUARDED_BINDING(Funke_Entity_GetIsStatic);
		b.Entity_SetIsStatic = FNK_GUARDED_BINDING(Funke_Entity_SetIsStatic);
		b.Entity_GetIsEnabled            = FNK_GUARDED_BINDING(Funke_Entity_GetIsEnabled);
		b.Entity_GetIsEnabledInHierarchy = FNK_GUARDED_BINDING(Funke_Entity_GetIsEnabledInHierarchy);
		b.Entity_SetIsEnabled            = FNK_GUARDED_BINDING(Funke_Entity_SetIsEnabled);

		b.Entity_GetComponentPtr   = FNK_GUARDED_BINDING(Funke_Entity_GetComponentPtr);
		b.Entity_GetComponentPtrReadOnly = FNK_GUARDED_BINDING(Funke_Entity_GetComponentPtrReadOnly);
		b.Entity_GetComponentSize  = FNK_GUARDED_BINDING(Funke_Entity_GetComponentSize);

		// ── Dynamic component registration (appended for binary compat) ──
		b.Component_RegisterDynamic       = FNK_GUARDED_BINDING(Funke_Component_RegisterDynamic);
		b.Component_UnregisterAllDynamic  = FNK_GUARDED_BINDING(Funke_Component_UnregisterAllDynamic);

		b.Entity_GetOwningSceneId   = FNK_GUARDED_BINDING(Funke_Entity_GetOwningSceneId);
	}
} // namespace Funke
