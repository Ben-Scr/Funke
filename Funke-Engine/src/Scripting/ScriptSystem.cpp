#include "pch.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Scripting/ScriptSystemInternal.hpp"
#include "Scripting/ScriptBuiltInHostsInternal.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Components/Tags.hpp"
#if FUNKE_WITH_PHYSICS2D
#include "Physics/Collision2D.hpp"
#include "Physics/ContactEventDiagnostics.hpp"
#endif
#if FUNKE_WITH_PHYSICS3D
#include "Physics3D/PhysicsWorld3D.hpp"
#endif
#include "Core/Log.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Profiling/Profiler.hpp"

#include <algorithm>
#include <atomic>
#include <unordered_map>
#include <chrono>
#include <optional>
#include <string>

// Scheduling only: which script gets which event, in which order. Everything a script language does with it
// lives behind ScriptLanguageHost (ManagedScriptHost.cpp, NativeScriptLanguageHost.cpp, BoltScriptHost.cpp).

namespace Funke {

	using namespace ScriptSystemInternal;

	namespace {
		// Hosts that recompile on their own (QueueChangedScripts) reload on the frame after the change was seen.
		std::optional<int> s_HostRebuildFrame;
		std::chrono::steady_clock::time_point s_HostRebuildStarted;

		void QueueHostRebuild(bool force) {
			if (ScriptHosts::QueueChangedScripts(force) && !s_HostRebuildFrame) {
				s_HostRebuildFrame = Time::GetFrameCount();
				s_HostRebuildStarted = std::chrono::steady_clock::now();
			}
		}

		// Counted for C#, native and self-compiling hosts alike.
		uint64_t s_CompletedRebuilds = 0;
		// Guards queued rebuilds: one that loads its library in the middle of a teardown would race it.
		std::atomic<bool> s_TeardownInProgress{ false };

		// The per-frame walks used to visit every ScriptComponent, and every entity holding a C# IComponent has one
		// (an Inspector entry): 100k pooled entities cost ~25 ms a frame. They now walk cached lists of the entities
		// whose scripts have work there, rebuilt when a script entry is added or changes state, an assembly loads or
		// ScriptComponents come or go.
		struct RunnableCache {
			uint64_t Generation = ~0ull;
			size_t ComponentCount = ~size_t(0);
			std::vector<EntityHandle> Update;
			std::vector<EntityHandle> FixedUpdate;
		};
		std::unordered_map<const Scene*, RunnableCache> s_RunnableCaches;
		std::atomic<uint64_t> s_ScriptListGeneration{ 0 };

		// Each dispatch owns its snapshot through callbacks, including nested updates and scene teardown.
		thread_local std::vector<EntityHandle> t_SpareSnapshot;
		struct RunnableSnapshot {
			std::vector<EntityHandle> Entities;

			RunnableSnapshot() { Entities.swap(t_SpareSnapshot); }
			~RunnableSnapshot() {
				Entities.clear();
				Entities.swap(t_SpareSnapshot);
			}
			RunnableSnapshot(const RunnableSnapshot&) = delete;
			RunnableSnapshot& operator=(const RunnableSnapshot&) = delete;
		};

		// A snapshot (user callbacks may change the scene) of the enabled entities with work in this walk.
		void CollectRunnableScriptEntities(Scene& scene, ScriptCallback walk, std::vector<EntityHandle>& result)
		{
			FUNKE_PROFILE_SCOPE("Scripts.Snapshot");
			RunnableCache& cache = s_RunnableCaches[&scene];
			const uint64_t generation = GetScriptListGeneration();
			const size_t count = scene.GetRegistry().storage<ScriptComponent>().size();
			if (cache.Generation != generation || cache.ComponentCount != count) {
				CollectFrameScriptEntities(scene, cache.Update, cache.FixedUpdate);
				cache.Generation = generation;
				cache.ComponentCount = count;
			}
			const std::vector<EntityHandle>& entities = walk == ScriptCallback_FixedUpdate ? cache.FixedUpdate : cache.Update;
			FUNKE_PROFILE_VALUE("Scripts.SnapshotAllocations", entities.size() > result.capacity() ? 1.0f : 0.0f);
			result.reserve(entities.size());
			FUNKE_PROFILE_VALUE("Scripts.SnapshotBytes", float(result.capacity() * sizeof(EntityHandle)));
			const auto& registry = scene.GetRegistry();
			const auto* disabled = registry.storage<DisabledTag>();
			// Freeze enabled membership before callbacks. The script pool checks
			// each handle's generation again immediately before dispatch.
			if (!disabled || disabled->empty()) {
				result.assign(entities.begin(), entities.end());
				return;
			}
			for (EntityHandle entity : entities) {
				if (!disabled->contains(entity)) result.push_back(entity);
			}
		}

		// The host that runs this script, or for a script whose language is not known yet the first host that adopts such scripts.
		ScriptLanguageHost* FindHostFor(const ScriptInstance& instance) {
			if (ScriptLanguageHost* host = ScriptHosts::Find(instance.GetType())) return host;
			if (instance.GetType() != ScriptType::Unknown) return nullptr;
			for (ScriptLanguageHost* host : ScriptHosts::All()) {
				if (host->AdoptsUnknownScripts()) return host;
			}
			return nullptr;
		}
	}

	ScriptSystemInternal::TeardownGuard::TeardownGuard() { s_TeardownInProgress.store(true, std::memory_order_release); }
	ScriptSystemInternal::TeardownGuard::~TeardownGuard() { s_TeardownInProgress.store(false, std::memory_order_release); }
	bool ScriptSystemInternal::IsTeardownInProgress() { return s_TeardownInProgress.load(std::memory_order_acquire); }
	void ScriptSystemInternal::CountCompletedRebuild() { ++s_CompletedRebuilds; }

	void BumpScriptListGeneration() { s_ScriptListGeneration.fetch_add(1, std::memory_order_relaxed); }
	uint64_t GetScriptListGeneration() { return s_ScriptListGeneration.load(std::memory_order_relaxed); }

	// Sends an event to every script instance a dispatch-style host runs; native instances receive application events here too.
	static void DispatchHostSceneEvent(Scene& scene, ScriptHostEvent event)
	{
		ScriptSceneScope sceneScope(scene);
		for (EntityHandle entity : CollectScriptEntities(scene)) {
			ForEachScriptOnEntitySafe(scene, entity, [&](ScriptComponent&, ScriptInstance& instance, size_t) {
				if (RunsOnLanguageHost(instance.GetType()) || (instance.HasNativeInstance() && event != ScriptHostEvent::Enable))
					ScriptHosts::Dispatch(instance, entity, event);
				return true;
			});
		}
	}

	void ScriptHosts::Broadcast(Event event)
	{
		BroadcastSystems(event);
		if (All().empty()) return;
		ForEachLoadedScene([event](Scene& scene) {
			if (scene.IsSystemEnabled<ScriptSystem>()) DispatchHostSceneEvent(scene, event);
		});
	}

	void ScriptSystem::DispatchSceneTeardown(ScriptLanguageHost& host, Scene& scene)
	{
		ScriptSceneScope sceneScope(scene);
		std::vector<EntityHandle> entities;
		for (auto entity : scene.GetRegistry().view<ScriptComponent>()) entities.push_back(entity);
		for (auto entity : entities) {
			ForEachScriptOnEntitySafe(scene, entity, [&](ScriptComponent&, ScriptInstance& instance, size_t) {
				if (instance.GetType() == host.GetScriptType()) host.Dispatch(instance, entity, ScriptHostEvent::Destroy, {});
				return true;
			});
		}
	}

	void ScriptSystem::DispatchSubtreeEnable(ScriptLanguageHost& host, Scene& scene, std::span<const EntityHandle> entities)
	{
		for (EntityHandle entity : entities) {
			ForEachScriptOnEntitySafe(scene, entity, [&](ScriptComponent&, ScriptInstance& instance, size_t) {
				if (instance.GetType() == host.GetScriptType()) host.Dispatch(instance, entity, ScriptHostEvent::Enable, {});
				return true;
			});
		}
	}

	void ScriptSystem::Awake(Scene& scene)
	{
		m_LastScene = &scene;

		// Skipped here so launcher doesn't lock Funke-ScriptCore.dll while editor rebuilds it.
		auto* app = Application::GetInstance();
		if (app && !app->GetConfiguration().EnableScripting) {
			return;
		}

		auto enableHostScripts = [&scene] {
			if (!Application::IsEditor() || Application::GetIsPlaying())
				DispatchHostSceneEvent(scene, ScriptHostEvent::Enable);
		};

		++m_ActiveSystemCount;
		if (m_PollingOwner == nullptr) {
			m_PollingOwner = this;
		}
		if (m_ActiveSystemCount > 1) {
			enableHostScripts();
			// The first scene started the runtimes; later scenes only wake their own scripts.
			for (ScriptLanguageHost* host : ScriptHosts::All()) host->AwakeScene(scene, false);
			return;
		}

#if FUNKE_WITH_PHYSICS2D
		// A new session: a class that still cannot receive contacts is reported again.
		ContactEventDiagnostics::Reset();
#endif
		for (ScriptLanguageHost* host : ScriptHosts::All()) host->StartRuntime(scene);
		enableHostScripts();
		for (ScriptLanguageHost* host : ScriptHosts::All()) host->StartProject(*this);
		for (ScriptLanguageHost* host : ScriptHosts::All()) host->AwakeScene(scene, true);
	}

	void ScriptSystem::AwakeDeferredScripts(Scene& scene)
	{
		for (ScriptLanguageHost* host : ScriptHosts::All()) host->AwakeDeferredScripts(scene);
	}

	bool ScriptSystem::RequestRebuildAndReloadAll()
	{
		const bool wasRebuilding = IsRebuilding();
		QueueHostRebuild(true);
		for (ScriptLanguageHost* host : ScriptHosts::All()) host->RequestRebuild(*this);
		return IsRebuilding() || wasRebuilding;
	}

	bool ScriptSystem::IsRebuilding() const
	{
		if (s_HostRebuildFrame.has_value()) return true;
		for (ScriptLanguageHost* host : ScriptHosts::All()) {
			if (host->HasPendingRebuild()) return true;
		}
		return false;
	}

	bool ScriptSystem::ReloadManagedAssemblies()
	{
		ScriptLanguageHost* host = ScriptHosts::Find(ScriptType::Managed);
		return host && host->ReloadProgram();
	}

	bool ScriptSystem::IsScriptRebuildRunning() const
	{
		const ScriptLanguageHost* host = ScriptHosts::Find(ScriptType::Managed);
		return host && host->GetRunningRebuildStart().has_value();
	}

	bool ScriptSystem::IsNativeRebuildRunning() const
	{
		const ScriptLanguageHost* host = ScriptHosts::Find(ScriptType::Native);
		return host && host->GetRunningRebuildStart().has_value();
	}

	std::string ScriptSystem::GetLastRebuildOutput()
	{
		return ScriptHosts::RebuildErrors();
	}

	std::string ScriptSystem::GetLastRebuildWarnings()
	{
		return ScriptHosts::RebuildWarnings();
	}

	uint64_t ScriptSystem::GetCompletedRebuildCount()
	{
		return s_CompletedRebuilds;
	}

	float ScriptSystem::GetActiveRebuildElapsedSeconds() const
	{
		std::optional<std::chrono::steady_clock::time_point> startTime;
		for (ScriptLanguageHost* host : ScriptHosts::All()) {
			const auto hostStart = host->GetRunningRebuildStart();
			if (hostStart && (!startTime || *hostStart < *startTime)) startTime = hostStart;
		}
		if (!startTime && s_HostRebuildFrame) startTime = s_HostRebuildStarted;
		if (!startTime) return 0.0f;
		return std::chrono::duration<float>(std::chrono::steady_clock::now() - *startTime).count();
	}

	bool ScriptSystem::RemoveScript(Entity entity, size_t index)
	{
		Scene* scene = entity.GetScene();
		if (scene == nullptr) {
			return false;
		}

		if (!entity.HasComponent<ScriptComponent>()) {
			return false;
		}

		auto& scriptComp = entity.GetComponent<ScriptComponent>();
		if (index >= scriptComp.Scripts.size()) {
			return false;
		}

		// The host captures what it needs before the instance leaves the list and tears it down afterwards.
		const ScriptInstance& instance = scriptComp.Scripts[index];
		ScriptLanguageHost* host = ScriptHosts::Find(instance.GetType());
		std::function<void(Scene&, EntityHandle)> teardown = host ? host->PrepareRemoval(instance) : nullptr;

		const ScriptInstance removedInstance = std::move(scriptComp.Scripts[index]);
		const std::string& removedClassName = removedInstance.GetClassName();
		scriptComp.Scripts.erase(scriptComp.Scripts.begin() + static_cast<ptrdiff_t>(index));
		RemovePendingFieldValuesForClass(scriptComp, removedClassName);

		// Also remove the paired DynamicComponentStorage row for IComponent C# structs; Scripts-only removal would leave it dangling.
		auto& componentRegistry = SceneManager::GetComponentRegistry();
		if (const ComponentInfo* info = componentRegistry.FindBySerializedName(removedClassName)) {
			if (info->isDynamic && info->remove) {
				info->remove(entity);
			}
		}

		if (teardown) teardown(*scene, entity.GetHandle());

		scene->MarkDirty();
		return true;
	}

	void ScriptSystem::RemoveAllScripts(Entity entity)
	{
		if (entity.GetScene() == nullptr || !entity.HasComponent<ScriptComponent>()) {
			return;
		}

		auto& scriptComp = entity.GetComponent<ScriptComponent>();
		for (size_t index = scriptComp.Scripts.size(); index > 0; --index) {
			RemoveScript(entity, index - 1);
		}

		if (entity.IsValid() && entity.HasComponent<ScriptComponent>()) {
			auto& remaining = entity.GetComponent<ScriptComponent>();
			remaining.PendingFieldValues.clear();
			remaining.PendingFieldMetadata.clear();
		}
	}

	void ScriptSystem::SetScriptsEnabled(Entity entity, bool enabled)
	{
		Scene* scene = entity.GetScene();
		if (scene == nullptr || !entity.HasComponent<ScriptComponent>()) {
			return;
		}

		ScriptSceneScope sceneScope(*scene);
		const EntityHandle entityHandle = entity.GetHandle();
		// An entity that was disabled since load has no instances yet. Create them now (scene field values, OnAwake,
		// OnEnable) instead of on the next ScriptSystem pass, so a caller that enables the entity and then sets a field
		// through GetComponent<T>() gets a live instance whose value the scene data no longer overwrites.
		const bool createMissing = enabled && Application::GetIsPlaying() && scene->IsSystemEnabled<ScriptSystem>();
		ForEachScriptOnEntitySafe(*scene, entityHandle,
			[&](ScriptComponent& scriptComp, ScriptInstance& instance, size_t) -> bool {
			if (ScriptLanguageHost* host = FindHostFor(instance)) {
				host->SetInstanceEnabled(*scene, entityHandle, scriptComp, instance, enabled, createMissing);
			}
			return true;
		});
	}

	void ScriptSystem::CreateScriptInstancesNow(Scene& scene, EntityHandle root)
	{
		if (!Application::GetIsPlaying() || IsTeardownInProgress()
			|| !scene.IsValid(root) || !scene.IsSystemEnabled<ScriptSystem>()) {
			return;
		}
		if (!scene.HasComponent<ScriptComponent>(root) && scene.GetEntity(root).GetChildren().empty()) return;

		// Disabled entities stay asleep until enabled (SetScriptsEnabled), as in the scene-start pass.
		std::vector<EntityHandle> entities;
		std::vector<EntityHandle> pending{ root };
		while (!pending.empty()) {
			const EntityHandle entity = pending.back();
			pending.pop_back();
			if (!scene.IsValid(entity) || scene.HasComponent<DisabledTag>(entity)) continue;
			if (scene.HasComponent<ScriptComponent>(entity)) entities.push_back(entity);
			for (EntityHandle child : scene.GetEntity(entity).GetChildren()) pending.push_back(child);
		}
		if (entities.empty()) return;

		ScriptSceneScope sceneScope(scene);
		// Every instance exists before any host runs user code: a field pointing at another script of the subtree
		// resolves through GetComponent and would read null otherwise.
		for (ScriptLanguageHost* host : ScriptHosts::All()) host->CreateInstancesNow(scene, entities);
		for (ScriptLanguageHost* host : ScriptHosts::All()) host->AwakeCreatedInstances(scene);
	}

#if FUNKE_WITH_PHYSICS2D
	namespace {
		enum class CollisionDispatchPhase {
			Enter,
			Stay,
			Exit
		};

		void DispatchCollision2D(const Collision2D& collision, CollisionDispatchPhase phase)
		{
			const auto toManagedID = [](Scene* scene, EntityHandle entity) -> uint64_t {
				return scene && entity != entt::null && scene->IsValid(entity) ? ToManagedEntityID(*scene, entity) : 0;
			};

			const auto dispatchToEntity = [&](Scene* selfScene, EntityHandle self, Scene* otherScene, EntityHandle other,
				EntityHandle selfCollider, EntityHandle otherCollider) {
				if (!selfScene || !selfScene->IsValid(self)
					|| !selfScene->HasComponent<ScriptComponent>(self)
					|| selfScene->HasComponent<DisabledTag>(self)) {
					return;
				}

				Scene& scene = *selfScene;
				ScriptSceneScope sceneScope(scene);
				const uint64_t selfID = ToManagedEntityID(scene, self);
				const uint64_t otherID = otherScene && otherScene->IsValid(other)
					? ToManagedEntityID(*otherScene, other) : 0;
				const uint64_t entityAID = collision.sceneA && collision.sceneA->IsValid(collision.entityA)
					? ToManagedEntityID(*collision.sceneA, collision.entityA) : 0;
				const uint64_t entityBID = collision.sceneB && collision.sceneB->IsValid(collision.entityB)
					? ToManagedEntityID(*collision.sceneB, collision.entityB) : 0;

				using Event = ScriptHostEvent;
				const auto base = collision.isTrigger ? Event::TriggerEnter2D : Event::CollisionEnter2D;
				const auto event = static_cast<Event>(static_cast<int>(base) + static_cast<int>(phase));
				ScriptHostContact contact{ otherID, entityAID, entityBID,
					collision.isTrigger ? 0.0f : collision.contactPoint.x, collision.isTrigger ? 0.0f : collision.contactPoint.y };
				contact.Self = selfID;
				contact.SelfCollider = selfCollider != entt::null ? toManagedID(selfScene, selfCollider) : selfID;
				contact.OtherCollider = otherCollider != entt::null ? toManagedID(otherScene, otherCollider) : otherID;

				// Funke-based walk with re-fetch — collision callbacks are
				// user code that can AddScript (vector reallocation),
				// RemoveScript, or Destroy(self).
				ForEachScriptOnEntitySafe(scene, self,
					[&](ScriptComponent&, ScriptInstance& instance, size_t) -> bool {
						ScriptHosts::Dispatch(instance, self, event, contact);
						return true;
					});
			};

			// Each body hears the contact; a child collider of a compound body hears it too, as Self.
			const auto dispatchSide = [&](Scene* selfScene, EntityHandle self, Scene* otherScene, EntityHandle other) {
				const bool sideA = selfScene == collision.sceneA && self == collision.entityA;
				const EntityHandle selfCollider = sideA ? collision.colliderA : collision.colliderB;
				const EntityHandle otherCollider = sideA ? collision.colliderB : collision.colliderA;
				dispatchToEntity(selfScene, self, otherScene, other, selfCollider, otherCollider);
				if (selfCollider != entt::null && selfCollider != self) {
					dispatchToEntity(selfScene, selfCollider, otherScene, other, selfCollider, otherCollider);
				}
			};
			collision.ForEachParticipant(dispatchSide);
		}
	}

	void ScriptSystem::DispatchCollisionEnter2D(const Collision2D& collision)
	{
		DispatchCollision2D(collision, CollisionDispatchPhase::Enter);
	}

	void ScriptSystem::DispatchCollisionStay2D(const Collision2D& collision)
	{
		DispatchCollision2D(collision, CollisionDispatchPhase::Stay);
	}

	void ScriptSystem::DispatchCollisionExit2D(const Collision2D& collision)
	{
		DispatchCollision2D(collision, CollisionDispatchPhase::Exit);
	}
#endif

#if FUNKE_WITH_PHYSICS3D
	void ScriptSystem::DispatchCollision3D(const Collision3D& collision, CollisionPhase3D phase)
	{
		const auto dispatchToEntity = [&](Scene* scene, EntityHandle self, Scene* otherScene, EntityHandle other, const Vec3& normalTowardSelf, const Vec3& relativeVelocity) {
			// An earlier callback may have unloaded either scene.
			if (!scene || !scene->IsLoaded() || !scene->IsValid(self)
				|| !scene->HasComponent<ScriptComponent>(self)
				|| scene->HasComponent<DisabledTag>(self)) {
				return;
			}

			ScriptSceneScope sceneScope(*scene);
			const uint64_t selfID = ToManagedEntityID(*scene, self);
			const uint64_t otherID = otherScene && otherScene->IsLoaded() && otherScene->IsValid(other) ? ToManagedEntityID(*otherScene, other) : 0;
			using Event = ScriptHostEvent;
			const auto base = collision.IsTrigger ? Event::TriggerEnter3D : Event::CollisionEnter3D;
			const auto event = static_cast<Event>(static_cast<int>(base) + static_cast<int>(phase));
			ScriptHostContact contact{ otherID, 0, 0,
				collision.ContactPoint.x, collision.ContactPoint.y, collision.ContactPoint.z,
				normalTowardSelf.x, normalTowardSelf.y, normalTowardSelf.z };
			contact.Self = selfID;
			contact.RelativeVelocityX = relativeVelocity.x;
			contact.RelativeVelocityY = relativeVelocity.y;
			contact.RelativeVelocityZ = relativeVelocity.z;
			ForEachScriptOnEntitySafe(*scene, self,
				[&](ScriptComponent&, ScriptInstance& instance, size_t) -> bool {
					ScriptHosts::Dispatch(instance, self, event, contact);
					return true;
				});
		};

		// Collision3D::Normal points from A to B; RelativeVelocity is B's minus A's.
		dispatchToEntity(collision.SceneA, collision.EntityA, collision.SceneB, collision.EntityB, -collision.Normal, collision.RelativeVelocity);
		if (collision.EntityB != collision.EntityA || collision.SceneB != collision.SceneA) {
			dispatchToEntity(collision.SceneB, collision.EntityB, collision.SceneA, collision.EntityA, collision.Normal, -collision.RelativeVelocity);
		}
	}
#endif

	void ScriptSystem::OnPreRender(Scene& scene)
	{
		(void)scene;
		if (m_PollingOwner == nullptr) {
			m_PollingOwner = this;
		}
		if (m_PollingOwner != this) {
			return;
		}

		// Skip file watcher polling while a script is being created/renamed
		if (!m_SuppressRecompile && m_AutoRecompileEnabled) {
			for (ScriptLanguageHost* host : ScriptHosts::All()) host->PollSourceChanges(*this);
			if (Application::IsEditor()) QueueHostRebuild(false);
		}

		if (s_HostRebuildFrame && *s_HostRebuildFrame != Time::GetFrameCount()) {
			s_HostRebuildFrame.reset();
			if (ScriptHosts::ReloadQueuedScripts()) ++s_CompletedRebuilds;
		}

		for (ScriptLanguageHost* host : ScriptHosts::All()) host->FinishRebuilds(*this);
	}

	void ScriptSystem::Update(Scene& scene)
	{
		FUNKE_PROFILE_SCOPE("Scripts");
		m_LastScene = &scene;
		ScriptSceneScope sceneScope(scene);

		// Snapshot: user Update() may add/remove ScriptComponents and entities.
		RunnableSnapshot snapshot;
		CollectRunnableScriptEntities(scene, ScriptCallback_Update, snapshot.Entities);

		auto& scripts = scene.GetRegistry().storage<ScriptComponent>();
		for (EntityHandle entity : snapshot.Entities)
		{
			ForEachScriptInPoolSafe(scripts, entity,
				[&, entity](ScriptComponent& scriptCompRef, ScriptInstance& instanceRef, size_t) -> bool {
					// Use pointers so a host can rebind after any user callback that reallocates ScriptComponent::Scripts.
					ScriptInstance* instance = &instanceRef;
					ScriptComponent* scriptComp = &scriptCompRef;

					if (instance->GetClassName().empty()) return true;

					if (!instance->IsBound())
						instance->Bind(entity);

					if (RunsOnLanguageHost(instance->GetType())) {
						ScriptHosts::Dispatch(*instance, entity, ScriptHostEvent::Update);
						return true;
					}

					if (!instance->HasAnyInstance())
					{
						// A script whose language is unknown goes to the first host that has its class.
						ScriptLanguageHost* creator = nullptr;
						for (ScriptLanguageHost* host : ScriptHosts::All()) {
							if (host->TryCreateInstance(scene, entity, *instance)) {
								creator = host;
								break;
							}
						}
						if (!creator || !instance->HasAnyInstance())
							return true;

						creator->OnInstanceCreated(scene, entity, *scriptComp, instance);
						if (!instance) return true;
					}

					ScriptHosts::Dispatch(*instance, entity, ScriptHostEvent::Update);
					return true;
				});
		}
	}

	// Skips bind/start bookkeeping; instance must already be Bound + Started by Update.
	void ScriptSystem::FixedUpdate(Scene& scene)
	{
		FUNKE_PROFILE_SCOPE("Scripts.FixedUpdate");
		// ScriptSceneScope required: GetScene() is read by every NativeBindings call; wrong scene with additive scenes would silently no-op or null-deref.
		ScriptSceneScope sceneScope(scene);

		RunnableSnapshot snapshot;
		CollectRunnableScriptEntities(scene, ScriptCallback_FixedUpdate, snapshot.Entities);
		auto& scripts = scene.GetRegistry().storage<ScriptComponent>();
		for (EntityHandle entity : snapshot.Entities)
		{
			ForEachScriptInPoolSafe(scripts, entity,
				[&](ScriptComponent&, ScriptInstance& instance, size_t) -> bool {
					if (instance.GetClassName().empty() || !instance.IsBound() || !instance.HasStarted()) return true;
					ScriptHosts::Dispatch(instance, entity, ScriptHostEvent::FixedUpdate);
					return true;
				});
		}
	}

	void ScriptSystem::OnDestroy(Scene& scene)
	{
		s_RunnableCaches.erase(&scene);
		if (m_PollingOwner == this) {
			m_PollingOwner = nullptr;
		}

		for (ScriptLanguageHost* host : ScriptHosts::All()) host->TeardownScene(scene);

		if (m_ActiveSystemCount > 0) {
			--m_ActiveSystemCount;
		}
		if (m_ActiveSystemCount > 0) {
			return;
		}

		s_HostRebuildFrame.reset();
		ScriptHosts::Shutdown();
		m_LastScene = nullptr;
		m_SuppressRecompile = false;
		m_PollingOwner = nullptr;
	}

} // namespace Funke
