#include "pch.hpp"
#include "Scripting/ScriptBindingsInternal.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Core/Application.hpp"
#include "Scene/SceneExecutionContext.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/WorldOrigin.hpp"
#include "Scene/SceneDefinition.hpp"
#include "Scene/ProjectSceneLoader.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Project/ProjectManager.hpp"
#include "Project/FunkeProject.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/Tags.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace Funke {
	using namespace ScriptBindingDetail;

#if FUNKE_WITH_2D
	bool SetParentKeepingWorld2D(Scene& scene, EntityHandle handle, Entity newParent);
#endif
#if FUNKE_WITH_3D
	bool SetParentKeepingWorld3D(Scene& scene, EntityHandle handle, Entity newParent);
#endif

	// ── Scene ───────────────────────────────────────────────────────────

	static int Funke_Scene_GetActiveSceneNameBuffer(char* outBuffer, int capacity)
	{
		FNK_BINDING_TRY {
			Scene* scene = GetScene();
			if (!scene) return CopyCStringToBuffer("", outBuffer, capacity);
			return CopyCStringToBuffer(scene->GetName().c_str(), outBuffer, capacity);
		} FNK_BINDING_CATCH(CopyCStringToBuffer("", outBuffer, capacity));
	}

	static int CountSceneEntities(const Scene& scene) {
		// Live entities are the packed part of the entity storage.
		const auto* entities = scene.GetRegistry().storage<entt::entity>();
		return entities ? static_cast<int>(entities->free_list()) : 0;
	}

	static int Funke_Scene_GetEntityCount() {
		Scene* scene = GetScene();
		if (!scene) return 0;
		return CountSceneEntities(*scene);
	}

	static int Funke_Scene_GetEntityCountByName(const char* sceneName) {
		if (!sceneName || sceneName[0] == '\0') return 0;
		auto scene = SceneManager::GetLoadedScene(sceneName).lock();
		if (!scene || !scene->IsLoaded()) return 0;
		return CountSceneEntities(*scene);
	}

	static int Funke_Scene_GetEntityNameByUUIDBuffer(uint64_t uuid, char* outBuffer, int capacity)
	{
		Scene* scene = GetScene();
		if (!scene) return CopyCStringToBuffer("", outBuffer, capacity);

		Scene* resolvedScene = nullptr;
		EntityHandle resolvedHandle = entt::null;
		if (ResolveEntityReference(uuid, resolvedScene, resolvedHandle)
			&& resolvedScene
			&& resolvedScene->HasComponent<NameComponent>(resolvedHandle)) {
			return CopyCStringToBuffer(resolvedScene->GetComponent<NameComponent>(resolvedHandle).Name.c_str(), outBuffer, capacity);
		}

		auto view = scene->GetRegistry().view<UUIDComponent, NameComponent>();
		for (auto [ent, uuidComp, nameComp] : view.each()) {
			if (static_cast<uint64_t>(uuidComp.Id) == uuid) {
				return CopyCStringToBuffer(nameComp.Name.c_str(), outBuffer, capacity);
			}
		}
		return CopyCStringToBuffer("", outBuffer, capacity);
	}

	static int LoadSceneByName(const char* sceneName, bool additive) {
		return ProjectSceneLoader::Load(sceneName ? std::string(sceneName) : std::string(), additive) ? 1 : 0;
	}

	static int Funke_Scene_LoadAdditive(const char* sceneName) {
		return LoadSceneByName(sceneName, true);
	}

	static int Funke_Scene_Load(const char* sceneName) {
		FNK_BINDING_TRY {
			return LoadSceneByName(sceneName, false);
		} FNK_BINDING_CATCH(0)
	}

	static void Funke_Scene_Unload(const char* sceneName) {
		ProjectSceneLoader::Unload(sceneName ? sceneName : "");
	}

	static int Funke_Scene_SetActive(const char* sceneName) {
		return SceneManager::SetActiveScene(sceneName) ? 1 : 0;
	}

	static int Funke_Scene_Reload(const char* sceneName) {
		return ProjectSceneLoader::Reload(sceneName ? sceneName : "") ? 1 : 0;
	}

	static int Funke_Scene_SetSceneSystemEnabled(const char* sceneName, const char* className, int enabled) {
		if (!sceneName || !className || sceneName[0] == '\0' || className[0] == '\0') return 0;
		auto scene = SceneManager::GetLoadedScene(sceneName).lock();
		return scene && scene->SetSceneSystemEnabled(className, enabled != 0) ? 1 : 0;
	}

	static int Funke_Scene_IsSceneSystemEnabled(const char* sceneName, const char* className) {
		if (!sceneName || !className || sceneName[0] == '\0' || className[0] == '\0') return 0;
		auto scene = SceneManager::GetLoadedScene(sceneName).lock();
		return scene && scene->IsSceneSystemEnabled(className) ? 1 : 0;
	}

	static void Funke_Scene_SetGlobalSystemEnabled(const char* className, int enabled) {
		ScriptEngine::SetGlobalSystemEnabled(className ? className : "", enabled != 0);
	}

	static int Funke_Scene_DoesSceneExist(const char* sceneName) {
		if (!sceneName || sceneName[0] == '\0') return 0;
		return SceneManager::HasSceneDefinition(sceneName) ? 1 : 0;
	}

	static int Funke_Scene_GetLoadedCount() {
		return static_cast<int>(SceneManager::GetLoadedSceneCount());
	}

	static int Funke_Scene_GetLoadedSceneNameAtBuffer(int index, char* outBuffer, int capacity)
	{
		if (index < 0) {
			return CopyCStringToBuffer("", outBuffer, capacity);
		}

		const Scene* scene = SceneManager::GetLoadedSceneAt(static_cast<size_t>(index));
		return CopyCStringToBuffer(scene ? scene->GetName().c_str() : "", outBuffer, capacity);
	}

	// ── Scene by GUID ───────────────────────────────────────────────────

	static std::string ResolveSceneNameForGuid(uint64_t sceneGuid) {
		if (sceneGuid == 0) return {};
		if (AssetRegistry::GetKind(sceneGuid) != AssetKind::Scene) return {};

		const std::string path = AssetRegistry::ResolvePath(sceneGuid);
		if (path.empty()) return {};

		return std::filesystem::path(path).stem().string();
	}

	static int Funke_Scene_LoadByGuid(uint64_t sceneGuid) {
		const std::string sceneName = ResolveSceneNameForGuid(sceneGuid);
		if (sceneName.empty()) {
			FNK_CORE_ERROR_TAG("ScriptBindings",
				"Scene_LoadByGuid: no Scene asset registered for GUID {}.", sceneGuid);
			return 0;
		}
		return LoadSceneByName(sceneName.c_str(), false);
	}

	static int Funke_Scene_LoadAdditiveByGuid(uint64_t sceneGuid) {
		const std::string sceneName = ResolveSceneNameForGuid(sceneGuid);
		if (sceneName.empty()) {
			FNK_CORE_ERROR_TAG("ScriptBindings",
				"Scene_LoadAdditiveByGuid: no Scene asset registered for GUID {}.", sceneGuid);
			return 0;
		}
		return LoadSceneByName(sceneName.c_str(), true);
	}

	static uint64_t BeginSceneLoadAsync(const std::string& name, bool additive, uint64_t guid = 0) {
		return ProjectSceneLoader::LoadAsync(name, additive,
			[name, guid](uint64_t operationId, const SceneLoadResult& result) {
				const auto scene = result.LoadedScene.lock();
				const int status = result.Status == SceneLoadStatus::Cancelled ? -1 : result && scene ? 1 : 0;
				ScriptEngine::RaiseSceneLoadCompleted(operationId, status, scene ? scene->GetName().c_str() : name.c_str(), guid);
			});
	}

	static uint64_t Funke_Scene_BeginLoadAsync(const char* sceneName, int additive) {
		return BeginSceneLoadAsync(sceneName ? sceneName : "", additive != 0);
	}

	static uint64_t Funke_Scene_BeginLoadByGuidAsync(uint64_t sceneGuid, int additive) {
		const std::string name = ResolveSceneNameForGuid(sceneGuid);
		return name.empty() ? 0 : BeginSceneLoadAsync(name, additive != 0, sceneGuid);
	}

	static int Funke_Scene_CancelLoadAsync(uint64_t operationId) {
		return SceneManager::CancelSceneLoad(operationId) ? 1 : 0;
	}

	static uint64_t Funke_Scene_PreloadAsync(const char* sceneName) {
		const std::string name = sceneName ? sceneName : "";
		return ProjectSceneLoader::PreloadAsync(name, [name](uint64_t id, const SceneLoadResult& result) {
			ScriptEngine::RaiseSceneLoadCompleted(id, result.Status == SceneLoadStatus::Cancelled ? -1 : result ? 1 : 0, name.c_str(), 0);
		});
	}

	static uint64_t Funke_Scene_PreloadByGuidAsync(uint64_t guid) {
		const auto name = ResolveSceneNameForGuid(guid);
		return name.empty() ? 0 : Funke_Scene_PreloadAsync(name.c_str());
	}

	static int Funke_Scene_ActivatePreloaded(uint64_t id, int additive) {
		return SceneManager::ActivatePreloadedScene(id, additive != 0, [](uint64_t operationId, const SceneLoadResult& result) {
			const auto scene = result.LoadedScene.lock();
			ScriptEngine::RaiseSceneLoadCompleted(operationId, result.Status == SceneLoadStatus::Cancelled ? -1 : result && scene ? 1 : 0,
				scene ? scene->GetName().c_str() : "", 0);
		}) ? 1 : 0;
	}

	static int Funke_Scene_GetLoadProgress(uint64_t id, int* phase, float* progress) {
		const auto state = SceneManager::GetSceneLoadProgress(id);
		if (!state || !phase || !progress) return 0;
		*phase = static_cast<int>(state->Phase);
		*progress = state->Progress;
		return 1;
	}

	static void Funke_Scene_UnloadByGuid(uint64_t sceneGuid) {
		const std::string sceneName = ResolveSceneNameForGuid(sceneGuid);
		if (sceneName.empty()) {
			FNK_CORE_WARN_TAG("ScriptBindings",
				"Scene_UnloadByGuid: no Scene asset registered for GUID {}.", sceneGuid);
			return;
		}
		ProjectSceneLoader::Unload(sceneName);
	}

	static int Funke_Scene_SetActiveByGuid(uint64_t sceneGuid) {
		const std::string sceneName = ResolveSceneNameForGuid(sceneGuid);
		if (sceneName.empty()) return 0;
		return SceneManager::SetActiveScene(sceneName) ? 1 : 0;
	}

	static int Funke_Scene_ReloadByGuid(uint64_t sceneGuid) {
		const std::string sceneName = ResolveSceneNameForGuid(sceneGuid);
		if (sceneName.empty()) return 0;
		return ProjectSceneLoader::Reload(sceneName) ? 1 : 0;
	}

	static void Funke_WorldOrigin_Get(double* outX, double* outY, double* outZ) {
		const glm::dvec3& origin = WorldOrigin::Get();
		if (outX) *outX = origin.x;
		if (outY) *outY = origin.y;
		if (outZ) *outZ = origin.z;
	}

	static uint32_t Funke_WorldOrigin_GetEpoch() { return WorldOrigin::GetEpoch(); }

	static int Funke_WorldOrigin_Request(double x, double y, double z) { return WorldOrigin::Request(glm::dvec3(x, y, z)) ? 1 : 0; }

	static int Funke_Scene_DoesSceneExistByGuid(uint64_t sceneGuid) {
		return ResolveSceneNameForGuid(sceneGuid).empty() ? 0 : 1;
	}

	static uint64_t Funke_Scene_GetActiveSceneGuid() {
		Scene* scene = GetScene();
		if (!scene) return 0;
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) return 0;
		// Every SceneManager.GetActiveScene() asks, often per script and frame, and finding the file checks the disk.
		struct Known {
			std::string Name, Root;
			uint64_t Guid = 0;
			std::chrono::steady_clock::time_point Until;
		};
		static Known s_Known;
		const auto now = std::chrono::steady_clock::now();
		if (s_Known.Guid != 0 && now < s_Known.Until && s_Known.Name == scene->GetName() && s_Known.Root == project->AssetsDirectory) return s_Known.Guid;
		const std::string path = project->GetSceneFilePath(scene->GetName());
		if (path.empty()) return 0;
		s_Known = { scene->GetName(), project->AssetsDirectory, AssetRegistry::GetOrCreateAssetUUID(path), now + std::chrono::milliseconds(250) };
		return s_Known.Guid;
	}

	// ── NameComponent ───────────────────────────────────────────────────

	static int Funke_NameComponent_GetNameBuffer(uint64_t entityID, char* outBuffer, int capacity)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle) || !scene->HasComponent<NameComponent>(handle)) {
			return CopyCStringToBuffer("", outBuffer, capacity);
		}

		return CopyCStringToBuffer(scene->GetComponent<NameComponent>(handle).Name.c_str(), outBuffer, capacity);
	}

	static void Funke_NameComponent_SetName(uint64_t entityID, const char* name)
	{
		FNK_BINDING_TRY {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!ResolveEntityReference(entityID, scene, handle)) return;

			const std::string nextName = name ? name : "";
			if (nextName.empty()) {
				if (scene->HasComponent<NameComponent>(handle)) {
					scene->RemoveComponent<NameComponent>(handle);
					scene->MarkDirty();
				}
				return;
			}

			if (scene->HasComponent<NameComponent>(handle)) {
				scene->GetComponent<NameComponent>(handle).Name = nextName;
			}
			else {
				scene->AddComponent<NameComponent>(handle, nextName);
			}
			scene->MarkDirty();
		} FNK_BINDING_CATCH_VOID
	}

	// ── Entity hierarchy ──

	static uint64_t Funke_Entity_GetParent(uint64_t entityID)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;

		Entity parent = scene->GetEntity(handle).GetParent();
		if (!parent.IsValid()) return 0;
		return GetEntityScriptId(*scene, parent.GetHandle());
	}

	static int Funke_Entity_SetParent(uint64_t entityID, uint64_t parentEntityID, int worldPositionStays)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;

		Entity entity = scene->GetEntity(handle);

		// Resolve the new parent (0 == detach to scene root).
		Entity newParent = Entity::Null;
		if (parentEntityID != 0) {
			Scene* parentScene = nullptr;
			EntityHandle parentHandle = entt::null;
			if (!ResolveEntityReference(parentEntityID, parentScene, parentHandle)) return 0;

			// Cross-scene parenting would silently corrupt the parent's HierarchyComponent
			// (the child's handle wouldn't resolve in the parent's registry), so refuse it.
			if (parentScene != scene) {
				FNK_CORE_WARN_TAG("ScriptBinding", "Entity.SetParent across scenes is not supported");
				return 0;
			}
			newParent = scene->GetEntity(parentHandle);
		}

#if FUNKE_WITH_2D
		if (worldPositionStays != 0 && SetParentKeepingWorld2D(*scene, handle, newParent)) return 1;
#endif
#if FUNKE_WITH_3D
		if (worldPositionStays != 0 && SetParentKeepingWorld3D(*scene, handle, newParent)) return 1;
#endif
		(void)worldPositionStays;
		entity.SetParent(newParent);
		return 1;
	}

	static int Funke_Entity_GetChildCount(uint64_t entityID)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;
		return static_cast<int>(scene->GetEntity(handle).GetChildren().size());
	}

	static uint64_t Funke_Entity_GetChildAt(uint64_t entityID, int index)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;

		const auto& children = scene->GetEntity(handle).GetChildren();
		if (index < 0 || static_cast<size_t>(index) >= children.size()) return 0;
		return GetEntityScriptId(*scene, children[static_cast<size_t>(index)]);
	}

	static int Funke_Entity_GetChildren(uint64_t entityID, uint64_t* outIDs, int maxOut)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return 0;

		const auto& children = scene->GetEntity(handle).GetChildren();
		const int total = static_cast<int>(children.size());
		if (!outIDs || maxOut <= 0) return total;

		const int writeCount = std::min(total, maxOut);
		for (int i = 0; i < writeCount; ++i) {
			outIDs[i] = GetEntityScriptId(*scene, children[static_cast<size_t>(i)]);
		}
		return total;
	}

	void ScriptBindingDetail::PopulateSceneManagementBindings(NativeBindings& b) {
		b.NameComponent_GetNameBuffer = FNK_GUARDED_BINDING(Funke_NameComponent_GetNameBuffer);
		b.NameComponent_SetName = FNK_GUARDED_BINDING(Funke_NameComponent_SetName);

		b.Entity_GetParent = FNK_GUARDED_BINDING(Funke_Entity_GetParent);
		b.Entity_SetParent = FNK_GUARDED_BINDING(Funke_Entity_SetParent);
		b.Entity_GetChildCount = FNK_GUARDED_BINDING(Funke_Entity_GetChildCount);
		b.Entity_GetChildAt = FNK_GUARDED_BINDING(Funke_Entity_GetChildAt);
		b.Entity_GetChildren = FNK_GUARDED_BINDING(Funke_Entity_GetChildren);

		b.Scene_GetActiveSceneNameBuffer = FNK_GUARDED_BINDING(Funke_Scene_GetActiveSceneNameBuffer);
		b.Scene_GetEntityCount = FNK_GUARDED_BINDING(Funke_Scene_GetEntityCount);
		b.Scene_GetEntityCountByName = FNK_GUARDED_BINDING(Funke_Scene_GetEntityCountByName);
		b.Scene_LoadAdditive = FNK_GUARDED_BINDING(Funke_Scene_LoadAdditive);
		b.Scene_Load = FNK_GUARDED_BINDING(Funke_Scene_Load);
		b.Scene_Unload = FNK_GUARDED_BINDING(Funke_Scene_Unload);
		b.Scene_SetActive = FNK_GUARDED_BINDING(Funke_Scene_SetActive);
		b.Scene_Reload = FNK_GUARDED_BINDING(Funke_Scene_Reload);
		b.Scene_SetSceneSystemEnabled = FNK_GUARDED_BINDING(Funke_Scene_SetSceneSystemEnabled);
		b.Scene_IsSceneSystemEnabled = FNK_GUARDED_BINDING(Funke_Scene_IsSceneSystemEnabled);
		b.Scene_SetGlobalSystemEnabled = FNK_GUARDED_BINDING(Funke_Scene_SetGlobalSystemEnabled);
		b.Scene_DoesSceneExist = FNK_GUARDED_BINDING(Funke_Scene_DoesSceneExist);
		b.Scene_GetLoadedCount = FNK_GUARDED_BINDING(Funke_Scene_GetLoadedCount);
		b.Scene_GetLoadedSceneNameAtBuffer = FNK_GUARDED_BINDING(Funke_Scene_GetLoadedSceneNameAtBuffer);
		b.Scene_GetEntityNameByUUIDBuffer = FNK_GUARDED_BINDING(Funke_Scene_GetEntityNameByUUIDBuffer);

		// ── Scene load-by-GUID (appended for binary compat) ──
		b.Scene_LoadByGuid           = FNK_GUARDED_BINDING(Funke_Scene_LoadByGuid);
		b.Scene_LoadAdditiveByGuid   = FNK_GUARDED_BINDING(Funke_Scene_LoadAdditiveByGuid);
		b.Scene_BeginLoadAsync       = FNK_GUARDED_BINDING(Funke_Scene_BeginLoadAsync);
		b.Scene_BeginLoadByGuidAsync = FNK_GUARDED_BINDING(Funke_Scene_BeginLoadByGuidAsync);
		b.Scene_CancelLoadAsync      = FNK_GUARDED_BINDING(Funke_Scene_CancelLoadAsync);
		b.Scene_PreloadAsync        = FNK_GUARDED_BINDING(Funke_Scene_PreloadAsync);
		b.Scene_PreloadByGuidAsync  = FNK_GUARDED_BINDING(Funke_Scene_PreloadByGuidAsync);
		b.Scene_ActivatePreloaded   = FNK_GUARDED_BINDING(Funke_Scene_ActivatePreloaded);
		b.Scene_GetLoadProgress     = FNK_GUARDED_BINDING(Funke_Scene_GetLoadProgress);

		b.Scene_UnloadByGuid         = FNK_GUARDED_BINDING(Funke_Scene_UnloadByGuid);
		b.Scene_SetActiveByGuid      = FNK_GUARDED_BINDING(Funke_Scene_SetActiveByGuid);
		b.Scene_ReloadByGuid         = FNK_GUARDED_BINDING(Funke_Scene_ReloadByGuid);
		b.WorldOrigin_Get = FNK_GUARDED_BINDING(Funke_WorldOrigin_Get);
		b.WorldOrigin_GetEpoch = FNK_GUARDED_BINDING(Funke_WorldOrigin_GetEpoch);
		b.WorldOrigin_Request = FNK_GUARDED_BINDING(Funke_WorldOrigin_Request);
		b.Scene_DoesSceneExistByGuid = FNK_GUARDED_BINDING(Funke_Scene_DoesSceneExistByGuid);
		b.Scene_GetActiveSceneGuid   = FNK_GUARDED_BINDING(Funke_Scene_GetActiveSceneGuid);
	}
} // namespace Funke
