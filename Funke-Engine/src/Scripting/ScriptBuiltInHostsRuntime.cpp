#include "pch.hpp"
#include "Scripting/ScriptBuiltInHosts.hpp"
#include "Scripting/ScriptBuiltInHostsInternal.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Scripting/ScriptContext.hpp"
#include "Scripting/DataAssetManager.hpp"
#include "Scripting/ScriptSystemInternal.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Core/EngineModules.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/NativeScript.hpp"
#include "Scripting/NativeEditorWindow.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneExecutionContext.hpp"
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
#include "Serialization/Json.hpp"
#include <algorithm>
#include <exception>
#include <string>
#include "Utils/StringHelper.hpp"

namespace Funke {
	NativeScriptHost ScriptSystem::m_NativeHost;

	NativeScriptHost& ScriptSystem::GetNativeHost() { return m_NativeHost; }

	const std::string* ScriptSystem::GetNativeScriptFault(const ScriptInstance& instance) {
		return instance.IsFaultedAt(m_NativeHost.GetLoadGeneration()) ? &instance.GetFaultMessage() : nullptr;
	}

	bool ScriptSystem::RetryNativeScript(Entity entity, size_t index) {
		if (!entity.IsValid() || !entity.HasComponent<ScriptComponent>()) return false;
		auto& scripts = entity.GetComponent<ScriptComponent>().Scripts;
		if (index >= scripts.size() || !GetNativeScriptFault(scripts[index])) return false;
		scripts[index].ClearFault();
		FNK_CORE_INFO_TAG("ScriptSystem", "Retrying native script '{}'", scripts[index].GetClassName());
		return true;
	}

	using namespace ScriptSystemInternal;

	namespace {
		struct ManagedScriptTeardownState {
			uint32_t Handle = 0;
			bool WasEnabled = false;
		};

		struct NativeScriptTeardownState {
			NativeScript* Instance = nullptr;
			bool WasEnabled = false;
		};

		ManagedScriptTeardownState CaptureManagedTeardownState(const ScriptInstance& instance)
		{
			return {
				instance.GetGCHandle(),
				instance.HasEnabled()
			};
		}

		NativeScriptTeardownState CaptureNativeTeardownState(const ScriptInstance& instance)
		{
			return { instance.GetNativePtr(), instance.HasEnabled() };
		}

		void InvokeManagedScriptTeardown(Scene& scene, const ManagedScriptTeardownState& state)
		{
			if (state.Handle == 0 || !ScriptEngine::IsInitialized()) {
				return;
			}

			ScriptSceneScope sceneScope(scene);
			if (state.WasEnabled) {
				ScriptEngine::InvokeOnDisable(state.Handle);
			}
			ScriptEngine::InvokeOnDestroy(state.Handle);
			ScriptEngine::DestroyScriptInstance(state.Handle);
		}

		void InvokeNativeScriptTeardown(Scene& scene, const NativeScriptTeardownState& state, NativeScriptHost& nativeHost)
		{
			if (!state.Instance) {
				return;
			}

			ScriptSceneScope sceneScope(scene);
			if (nativeHost.IsLiveInstance(state.Instance)) {
				if (state.WasEnabled) {
					try { state.Instance->OnDisable(); }
					catch (...) { FNK_CORE_ERROR_TAG("ScriptSystem", "Native script failed during OnDisable"); }
				}
				nativeHost.DestroyInstance(state.Instance);
			}
		}

		void TeardownManagedScriptInstance(Scene& scene, ScriptInstance& instance)
		{
			if (!instance.HasManagedInstance()) {
				return;
			}

			// Unbind() before callbacks so the GCHandle is dropped even if IsInitialized() flips during teardown.
			const ManagedScriptTeardownState state = CaptureManagedTeardownState(instance);
			instance.Unbind();
			InvokeManagedScriptTeardown(scene, state);
		}

		void TeardownNativeScriptInstance(Scene& scene, ScriptInstance& instance, NativeScriptHost& nativeHost)
		{
			if (!instance.HasNativeInstance()) {
				return;
			}

			const NativeScriptTeardownState state = CaptureNativeTeardownState(instance);
			instance.Unbind();
			InvokeNativeScriptTeardown(scene, state, nativeHost);
		}

		template<typename Fn>
		bool TryInvokeNativeScript(const ScriptInstance& instance, const char* callbackName, Fn&& callback, std::string* outError = nullptr)
		{
			// Copy now: the callback may reallocate the entity's Scripts vector, leaving `instance` dangling.
			const std::string className = instance.GetClassName();
			std::string error;
			try {
				callback();
				return true;
			}
			catch (const std::exception& e) {
				error = std::string("failed during ") + callbackName + ": " + e.what();
			}
			catch (...) {
				error = std::string("failed during ") + callbackName + " with an unknown exception";
			}
			FNK_CORE_ERROR_TAG("ScriptSystem", "Native script '{}' {}. It stays stopped until the native scripts are rebuilt or it is retried.",
				className, error);
			if (outError) *outError = std::move(error);
			return false;
		}

		void FaultNativeScript(Scene& scene, ScriptInstance& live, std::string error) {
			live.SetFault(std::move(error), ScriptSystem::GetNativeHost().GetLoadGeneration());
			TeardownNativeScriptInstance(scene, live, ScriptSystem::GetNativeHost());
		}

		const char* NativeEventName(ScriptHostEvent event) {
			switch (event) {
				case ScriptHostEvent::Awake: return "OnAwake";
				case ScriptHostEvent::Enable: return "OnEnable";
				case ScriptHostEvent::Disable: return "OnDisable";
				case ScriptHostEvent::Start: return "Start";
				case ScriptHostEvent::Update: return "Update";
				case ScriptHostEvent::FixedUpdate: return "FixedUpdate";
				default: return "a callback";
			}
		}

		ScriptInstance* FindManagedScriptInstance(Scene& scene, EntityHandle entity, uint32_t handle)
		{
			if (handle == 0 || !scene.IsValid(entity) || !scene.HasComponent<ScriptComponent>(entity)) {
				return nullptr;
			}

			auto& scripts = scene.GetComponent<ScriptComponent>(entity).Scripts;
			auto it = std::find_if(scripts.begin(), scripts.end(),
				[handle](const ScriptInstance& instance) { return instance.GetGCHandle() == handle; });
			return it != scripts.end() ? &(*it) : nullptr;
		}

		ScriptInstance* FindNativeScriptInstance(Scene& scene, EntityHandle entity, NativeScript* nativePtr)
		{
			if (nativePtr == nullptr || !scene.IsValid(entity) || !scene.HasComponent<ScriptComponent>(entity)) {
				return nullptr;
			}

			auto& scripts = scene.GetComponent<ScriptComponent>(entity).Scripts;
			auto it = std::find_if(scripts.begin(), scripts.end(),
				[nativePtr](const ScriptInstance& instance) { return instance.GetNativePtr() == nativePtr; });
			return it != scripts.end() ? &(*it) : nullptr;
		}

		// Edit-mode instance values are authored state; gameplay changes must not overwrite it.
		void SnapshotManagedFieldsToPending(ScriptComponent& scriptComp, const ScriptInstance& instance) {
			if (!instance.HasManagedInstance()) return;
			if (Application::GetIsPlaying()) return;
			auto& callbacks = ScriptEngine::GetCallbacks();
			if (!callbacks.GetScriptFields) return;

			const char* rawJson = callbacks.GetScriptFields(static_cast<int32_t>(instance.GetGCHandle()));
			if (!rawJson || !*rawJson) return;

			Json::Value fields;
			if (!Json::TryParse(rawJson, fields, nullptr) || !fields.IsArray()) return;

			const std::string prefix = instance.GetClassName() + ".";
			for (const Json::Value& field : fields.GetArray()) {
				if (!field.IsObject()) continue;
				const Json::Value* nameNode = field.FindMember("name");
				const Json::Value* valueNode = field.FindMember("value");
				if (!nameNode || !valueNode) continue;
				const std::string name = nameNode->AsStringOr();
				if (name.empty()) continue;
				// Overwrite: the live instance is the freshest source — a stale
				// pending value (from a value applied earlier this session)
				// would otherwise shadow a runtime change.
				scriptComp.PendingFieldValues[prefix + name] = valueNode->AsStringOr();
			}
		}

		void ApplyPendingFieldValues(ScriptComponent& scriptComp, ScriptInstance& instance) {
			if (instance.HasNativeInstance()) {
				const std::string prefix = instance.GetClassName() + ".";
				for (const auto& [key, value] : scriptComp.PendingFieldValues) {
					if (key.size() > prefix.size() && key.rfind(prefix, 0) == 0) {
						ScriptSystem::GetNativeHost().SetFieldValue(instance.GetNativePtr(), key.substr(prefix.size()), value);
					}
				}
				return;
			}
			if (!instance.HasManagedInstance()) return;
			auto& callbacks = ScriptEngine::GetCallbacks();
			if (!callbacks.SetScriptField) return;

			// Snapshot before invoking setters: user property setters can add/remove scripts or
			// components, which invalidates scriptComp, its map, and instance.
			const std::string className = instance.GetClassName();
			const auto gcHandle = static_cast<int32_t>(instance.GetGCHandle());
			const std::string prefix = className + ".";
			std::vector<std::pair<std::string, std::string>> toApply;
			// Retain authored values for replacement instances after a Play-mode reload.
			for (const auto& [key, value] : scriptComp.PendingFieldValues) {
				if (key.starts_with(prefix)) toApply.emplace_back(key.substr(prefix.size()), value);
			}
			for (const auto& [fieldName, value] : toApply) {
				callbacks.SetScriptField(gcHandle, fieldName.c_str(), value.c_str());
			}
			if (!toApply.empty()) {
				// Once per spawned script: at info level this wrote thousands of lines in games that spawn a lot.
				FNK_CORE_TRACE_TAG("ScriptSystem",
					"Applied {} pending field value(s) for {}", toApply.size(), className);
			}
		}

		// Instances CreateInstancesNow made, until AwakeCreatedInstances wakes them.
		struct CreatedManagedInstance { EntityHandle Entity; uint32_t Handle; };
		std::vector<CreatedManagedInstance> s_CreatedManagedInstances;
	}

	void ScriptSystem::TeardownManagedScripts(Scene& scene)
	{
		if (!ScriptEngine::IsInitialized()) {
			return;
		}

		// RAII guard defers any watcher-triggered rebuild until teardown completes, preventing LoadUserAssembly while live GCHandles exist.
		struct TeardownGuard {
			TeardownGuard()  { ScriptSystem::m_TeardownInProgress.store(true,  std::memory_order_release); }
			~TeardownGuard() { ScriptSystem::m_TeardownInProgress.store(false, std::memory_order_release); }
		} guard;

		std::vector<EntityHandle> entities;
		auto view = scene.GetRegistry().view<ScriptComponent>();
		entities.reserve(view.size()); // single-component view: size() is exact, not a hint
		for (auto entity : view) entities.push_back(entity);

		for (EntityHandle entity : entities) {
			if (!scene.GetRegistry().valid(entity)) continue;
			if (!scene.GetRegistry().all_of<ScriptComponent>(entity)) continue;

			std::vector<ManagedScriptTeardownState> scripts;
			auto& scriptComp = scene.GetRegistry().get<ScriptComponent>(entity);
			scripts.reserve(scriptComp.Scripts.size());
			for (const ScriptInstance& instance : scriptComp.Scripts) {
				if (instance.HasManagedInstance()) {
					// In Edit mode only, preserve authored instance values before teardown.
					// In Play this is a no-op: PendingFieldValues must stay authored.
					// Optional IHotReloadState uses a separate transient managed snapshot.
					SnapshotManagedFieldsToPending(scriptComp, instance);
					scripts.push_back(CaptureManagedTeardownState(instance));
				}
			}

			for (const ManagedScriptTeardownState& script : scripts) {
				if (script.Handle == 0) continue;
				if (!scene.GetRegistry().valid(entity)) continue;
				if (scene.GetRegistry().all_of<ScriptComponent>(entity)) {
					auto& currentScripts = scene.GetRegistry().get<ScriptComponent>(entity).Scripts;
					if (auto it = std::find_if(currentScripts.begin(), currentScripts.end(),
						[handle = script.Handle](const ScriptInstance& instance) { return instance.GetGCHandle() == handle; });
						it != currentScripts.end()) {
						TeardownManagedScriptInstance(scene, *it);
						continue;
					}
				}
			}
		}

	}

	void ScriptSystem::TeardownNativeScripts(Scene& scene)
	{
		// Mirror TeardownManagedScripts — same race surface, different language.
		struct TeardownGuard {
			TeardownGuard()  { ScriptSystem::m_TeardownInProgress.store(true,  std::memory_order_release); }
			~TeardownGuard() { ScriptSystem::m_TeardownInProgress.store(false, std::memory_order_release); }
		} guard;

		std::vector<EntityHandle> entities;
		auto view = scene.GetRegistry().view<ScriptComponent>();
		entities.reserve(view.size()); // single-component view: size() is exact, not a hint
		for (auto entity : view) entities.push_back(entity);

		for (EntityHandle entity : entities) {
			if (!scene.GetRegistry().valid(entity)) continue;
			if (!scene.GetRegistry().all_of<ScriptComponent>(entity)) continue;

			std::vector<NativeScriptTeardownState> scripts;
			auto& scriptComp = scene.GetRegistry().get<ScriptComponent>(entity);
			scripts.reserve(scriptComp.Scripts.size());
			for (const ScriptInstance& instance : scriptComp.Scripts) {
				if (instance.HasNativeInstance()) {
					scripts.push_back(CaptureNativeTeardownState(instance));
				}
			}

			for (const NativeScriptTeardownState& script : scripts) {
				if (!script.Instance) continue;
				if (!scene.GetRegistry().valid(entity)) continue;
				if (scene.GetRegistry().all_of<ScriptComponent>(entity)) {
					auto& currentScripts = scene.GetRegistry().get<ScriptComponent>(entity).Scripts;
					if (auto it = std::find_if(currentScripts.begin(), currentScripts.end(),
						[ptr = script.Instance](const ScriptInstance& instance) { return instance.GetNativePtr() == ptr; });
						it != currentScripts.end()) {
						TeardownNativeScriptInstance(scene, *it, m_NativeHost);
						continue;
					}
				}
			}
		}

	}

	namespace ScriptSystemInternal {
		void ClearCreatedManagedInstances() {
			s_CreatedManagedInstances.clear();
		}

		// Three passes over the whole scene: every instance exists before any field is applied, so a field that
		// references a script on another entity resolves no matter which entity comes first; every field is set
		// before any OnAwake runs. AwakeCreatedInstances uses the same order for instantiated entities.
		void CreateAndAwakeManagedSceneScripts(Scene& scene)
		{
			ScriptSceneScope sceneScope(scene);
			std::vector<std::pair<EntityHandle, uint32_t>> created;
			for (EntityHandle entity : CollectScriptEntities(scene))
			{
				ForEachScriptOnEntitySafe(scene, entity,
					[entity, &created](ScriptComponent& scriptComp, ScriptInstance& instance, size_t) -> bool {
						if (instance.GetClassName().empty()) return true;
						if (!CanBeManagedScript(instance.GetType())) return true;
						if (!instance.IsBound()) {
							instance.Bind(entity);
						}
						if (!instance.HasManagedInstance()) scriptComp.MigrateManagedIdentities(ScriptEngine::ResolveManagedTypeName);
						if (!instance.HasManagedInstance() && ScriptEngine::ClassExists(instance.GetClassName())) {
							const uint32_t handle = ScriptEngine::CreateScriptInstance(instance.GetClassName(), entity);
							if (handle != 0) {
								instance.SetGCHandle(handle);
							}
						}
						if (instance.HasManagedInstance()) {
							created.emplace_back(entity, instance.GetGCHandle());
						}
						return true;
					});
			}
			// Setters and OnAwake can add or remove scripts or destroy entities: re-find each instance by handle.
			for (const auto& [entity, handle] : created) {
				if (ScriptInstance* instance = FindManagedScriptInstance(scene, entity, handle)) {
					ApplyPendingFieldValues(scene.GetComponent<ScriptComponent>(entity), *instance);
				}
			}
			for (const auto& [entity, handle] : created) {
				if (FindManagedScriptInstance(scene, entity, handle)) {
					ScriptEngine::InvokeAwake(handle);
				}
			}
		}
	}

	// Each C# ScriptInstance addresses its managed object through a GC handle.
	class ManagedScriptLanguageHost final : public ScriptLanguageHost {
	public:
		ScriptType GetScriptType() const override { return ScriptType::Managed; }
		std::optional<EngineModule> GetModule() const override { return EngineModule::CSharp; }
		bool AdoptsUnknownScripts() const override { return true; }

		void StartRuntime(Scene&) override { ScriptSystem::StartManagedRuntime(); }
		void StartProject(ScriptSystem& system) override { ScriptSystem::StartManagedProject(&system); }
		void AwakeScene(Scene& scene, bool firstScene) override { ScriptSystem::AwakeManagedScene(scene, firstScene); }
		void AwakeDeferredScripts(Scene& scene) override {
			if (ScriptEngine::IsInitialized() && ScriptEngine::TakeDeferredInstances()) CreateAndAwakeManagedSceneScripts(scene);
		}
		void TeardownScene(Scene& scene) override {
			if (ScriptEngine::IsInitialized()) ScriptSystem::TeardownManagedScripts(scene);
		}
		void Shutdown() override { ScriptSystem::ShutdownManaged(); }

		void PollSourceChanges(ScriptSystem& system) override {
			ScriptSystem::m_ScriptWatcher.Poll(1.0f);
			system.PollScriptDefines();
		}
		void FinishRebuilds(ScriptSystem& system) override { ScriptSystem::FinishManagedRebuild(&system); }
		void RequestRebuild(ScriptSystem& system) override { system.RebuildAndReloadScripts(); }
		bool HasPendingRebuild() const override { return ScriptSystem::m_RebuildTask != nullptr; }
		std::optional<std::chrono::steady_clock::time_point> GetRunningRebuildStart() const override {
			if (!IsTaskRunning(ScriptSystem::m_RebuildTask)) return std::nullopt;
			return ScriptSystem::m_RebuildTask->StartedAt;
		}
		std::string RebuildErrors() override { return ScriptSystem::m_ManagedRebuildError; }
		std::string RebuildWarnings() override { return ScriptSystem::m_ManagedRebuildWarnings; }

		bool TryCreateInstance(Scene&, EntityHandle entity, ScriptInstance& instance) override {
			const ScriptType scriptType = instance.GetType();
			if (scriptType != ScriptType::Managed && scriptType != ScriptType::Unknown) return false;
			if (!ScriptEngine::IsInitialized() || !ScriptEngine::ClassExists(instance.GetClassName())) return false;
			const uint32_t handle = ScriptEngine::CreateScriptInstance(instance.GetClassName(), entity);
			if (handle != 0)
				instance.SetGCHandle(handle);
			return instance.HasAnyInstance();
		}

		void OnInstanceCreated(Scene& scene, EntityHandle entity, ScriptComponent& scriptComp, ScriptInstance*& instance) override {
			// Capture before apply: property setters may AddScript, reallocating Scripts and dangling `instance`.
			const bool isManaged = instance->GetType() == ScriptType::Managed && instance->HasManagedInstance();
			const uint32_t awakeHandle = instance->GetGCHandle();
			ApplyPendingFieldValues(scriptComp, *instance);
			if (isManaged) {
				instance = FindManagedScriptInstance(scene, entity, awakeHandle);
				if (!instance) return;
				ScriptEngine::InvokeAwake(awakeHandle);
				// Rebind: user Awake may have AddScript'd, reallocating Scripts.
				instance = FindManagedScriptInstance(scene, entity, awakeHandle);
			}
		}

		void Dispatch(ScriptInstance& instanceRef, EntityHandle entity, ScriptHostEvent event, const ScriptHostContact& contact) override {
			using Event = ScriptHostEvent;
			ScriptInstance* instance = &instanceRef;
			if (event == Event::Update) {
				Scene* scene = ScriptContext::GetScene();
				if (!scene || !ScriptEngine::IsInitialized() || !instance->HasManagedInstance()) {
					return;
				}

				const uint32_t handle = instance->GetGCHandle();
				if (!instance->HasEnabled())
				{
					instance->MarkEnabled();
					ScriptEngine::InvokeOnEnable(handle);
					instance = FindManagedScriptInstance(*scene, entity, handle);
					if (!instance) return;
				}

				if (!instance->HasStarted())
				{
					instance->MarkStarted();
					ScriptEngine::InvokeStart(handle);
					instance = FindManagedScriptInstance(*scene, entity, handle);
					if (!instance) return;
#if FUNKE_WITH_PHYSICS2D
					// Once per instance. An unknown mask claims every callback and would warn for scripts without one.
					if (ScriptEngine::WantsCallback(*instance, ScriptCallback_Collision2D)
						&& instance->GetCallbackMask() != ScriptInstance::k_CallbackMaskUnknown) {
						ContactEventDiagnostics::WarnIfCollisionCallbacksCannotFire(*scene, entity, instance->GetClassName());
					}
#endif
				}
				if (ScriptEngine::WantsCallback(*instance, ScriptCallback_Update)) ScriptEngine::InvokeUpdate(handle);
				return;
			}
			if (event == Event::FixedUpdate) {
				if (!ScriptEngine::IsInitialized() || !instance->HasManagedInstance()) return;
				if (ScriptEngine::WantsCallback(*instance, ScriptCallback_FixedUpdate)) ScriptEngine::InvokeFixedUpdate(instance->GetGCHandle());
				return;
			}
#if FUNKE_WITH_PHYSICS2D
			if (event >= Event::CollisionEnter2D && event <= Event::TriggerExit2D) {
				if (!instance->HasManagedInstance() || !instance->HasEnabled()) {
					return;
				}
				const bool isTrigger = event >= Event::TriggerEnter2D;
				const int phase = static_cast<int>(event) - static_cast<int>(isTrigger ? Event::TriggerEnter2D : Event::CollisionEnter2D);
				if (phase == 1 && !ScriptEngine::WantsCallback(*instance,
					isTrigger ? ScriptCallback_TriggerStay2D : ScriptCallback_CollisionStay2D)) {
					return;
				}

				if (isTrigger) {
					ScriptEngine::InvokeTrigger2D(instance->GetGCHandle(), static_cast<int32_t>(phase), contact.Self, contact.Other, contact.A, contact.B, contact.SelfCollider, contact.OtherCollider);
					return;
				}

				switch (phase) {
				case 0:
					ScriptEngine::InvokeCollisionEnter2D(instance->GetGCHandle(), contact.Self, contact.Other, contact.A, contact.B, contact.X, contact.Y, contact.SelfCollider, contact.OtherCollider);
					break;
				case 1:
					ScriptEngine::InvokeCollisionStay2D(instance->GetGCHandle(), contact.Self, contact.Other, contact.A, contact.B, contact.X, contact.Y, contact.SelfCollider, contact.OtherCollider);
					break;
				case 2:
					ScriptEngine::InvokeCollisionExit2D(instance->GetGCHandle(), contact.Self, contact.Other, contact.A, contact.B, contact.X, contact.Y, contact.SelfCollider, contact.OtherCollider);
					break;
				}
				return;
			}
#endif
#if FUNKE_WITH_PHYSICS3D
			if (event >= Event::CollisionEnter3D && event <= Event::TriggerExit3D) {
				const bool isTrigger = event >= Event::TriggerEnter3D;
				const int phase = static_cast<int>(event) - static_cast<int>(isTrigger ? Event::TriggerEnter3D : Event::CollisionEnter3D);
				const bool skipStay = phase == static_cast<int>(CollisionPhase3D::Stay) && !ScriptEngine::WantsCallback(*instance,
					isTrigger ? ScriptCallback_TriggerStay3D : ScriptCallback_CollisionStay3D);
				if (instance->HasManagedInstance() && instance->HasEnabled() && !skipStay) {
					ScriptEngine::InvokeCollision3D(instance->GetGCHandle(), static_cast<int32_t>(phase), isTrigger,
						contact.Self, contact.Other, Vec3{ contact.X, contact.Y, contact.Z }, Vec3{ contact.NormalX, contact.NormalY, contact.NormalZ },
						Vec3{ contact.RelativeVelocityX, contact.RelativeVelocityY, contact.RelativeVelocityZ });
				}
				return;
			}
#endif
			(void)entity;
			(void)contact;
		}

		void SetInstanceEnabled(Scene& scene, EntityHandle entityHandle, ScriptComponent& scriptComp, ScriptInstance& instance,
			bool enabled, bool createMissing) override
		{
			if (!ScriptEngine::IsInitialized()) return;
			if (createMissing && !instance.HasAnyInstance()
				&& (instance.GetType() == ScriptType::Managed || instance.GetType() == ScriptType::Unknown)
				&& !instance.GetClassName().empty()
				&& ScriptEngine::ClassExists(instance.GetClassName()))
			{
				if (!instance.IsBound()) {
					instance.Bind(entityHandle);
				}
				const uint32_t created = ScriptEngine::CreateScriptInstance(instance.GetClassName(), entityHandle);
				if (created == 0) {
					return;
				}
				instance.SetGCHandle(created);
				// Setters and OnAwake can add or remove scripts, which reallocates Scripts and dangles `instance`.
				ApplyPendingFieldValues(scriptComp, instance);
				ScriptEngine::InvokeAwake(created);
				ScriptInstance* live = FindManagedScriptInstance(scene, entityHandle, created);
				if (live && !live->HasEnabled()) {
					live->MarkEnabled();
					ScriptEngine::InvokeOnEnable(created);
				}
				return;
			}
			if (!instance.HasManagedInstance()) {
				return;
			}

			const uint32_t handle = instance.GetGCHandle();
			if (enabled && !instance.HasEnabled()) {
				instance.MarkEnabled();
				ScriptEngine::InvokeOnEnable(handle);
			}
			else if (!enabled && instance.HasEnabled()) {
				instance.MarkDisabled();
				ScriptEngine::InvokeOnDisable(handle);
			}
		}

		std::function<void(Scene&, EntityHandle)> PrepareRemoval(const ScriptInstance& instance) override {
			const ManagedScriptTeardownState state = CaptureManagedTeardownState(instance);
			return [state](Scene& scene, EntityHandle) { InvokeManagedScriptTeardown(scene, state); };
		}

		void CreateInstancesNow(Scene& scene, std::span<const EntityHandle> entities) override {
			s_CreatedManagedInstances.clear();
			for (EntityHandle entity : entities) {
				ForEachScriptOnEntitySafe(scene, entity,
					[&](ScriptComponent&, ScriptInstance& instance, size_t) -> bool {
					if (!ScriptEngine::IsInitialized() || instance.HasAnyInstance() || instance.GetClassName().empty()
						|| (instance.GetType() != ScriptType::Managed && instance.GetType() != ScriptType::Unknown)
						|| !ScriptEngine::ClassExists(instance.GetClassName())) {
						return true;
					}
					if (!instance.IsBound()) {
						instance.Bind(entity);
					}
					const uint32_t handle = ScriptEngine::CreateScriptInstance(instance.GetClassName(), entity);
					if (handle != 0) {
						instance.SetGCHandle(handle);
						s_CreatedManagedInstances.push_back({ entity, handle });
					}
					return true;
				});
			}
		}

		void AwakeCreatedInstances(Scene& scene) override {
			// User code below can instantiate again, which refills the list: work on this batch only.
			const std::vector<CreatedManagedInstance> created = std::move(s_CreatedManagedInstances);
			s_CreatedManagedInstances.clear();
			// Re-find each instance after user code (setters, OnAwake) ran: it may have added scripts or destroyed entities.
			for (const CreatedManagedInstance& c : created) {
				if (ScriptInstance* instance = FindManagedScriptInstance(scene, c.Entity, c.Handle)) {
					ApplyPendingFieldValues(scene.GetComponent<ScriptComponent>(c.Entity), *instance);
				}
			}
			for (const CreatedManagedInstance& c : created) {
				if (FindManagedScriptInstance(scene, c.Entity, c.Handle)) {
					ScriptEngine::InvokeAwake(c.Handle);
				}
			}
			for (const CreatedManagedInstance& c : created) {
				if (!scene.IsValid(c.Entity) || scene.HasComponent<DisabledTag>(c.Entity)) continue;
				ScriptInstance* live = FindManagedScriptInstance(scene, c.Entity, c.Handle);
				if (live && !live->HasEnabled()) {
					live->MarkEnabled();
					ScriptEngine::InvokeOnEnable(c.Handle);
				}
			}
		}
	};

	namespace {
		void InvokeNativeEvent(NativeScript& script, ScriptHostEvent event, const ScriptHostContact& contact = {}) {
			using Event = ScriptHostEvent;
			switch (event) {
			case Event::Awake: script.OnAwake(); break;
			case Event::Enable: script.OnEnable(); break;
			case Event::Disable: script.OnDisable(); break;
			case Event::Start: script.Start(); break;
			case Event::Update: script.Update(); break;
			case Event::FixedUpdate: script.FixedUpdate(); break;
			case Event::ApplicationStart: script.OnApplicationStart(); break;
			case Event::ApplicationPaused: script.OnApplicationPaused(); break;
			case Event::ApplicationQuit: script.OnApplicationQuit(); break;
			case Event::FocusGained: script.OnApplicationFocus(true); break;
			case Event::FocusLost: script.OnApplicationFocus(false); break;
			case Event::CollisionEnter2D: script.OnCollisionEnter2D(contact); break;
			case Event::CollisionStay2D: script.OnCollisionStay2D(contact); break;
			case Event::CollisionExit2D: script.OnCollisionExit2D(contact); break;
			case Event::TriggerEnter2D: script.OnTriggerEnter2D(contact); break;
			case Event::TriggerStay2D: script.OnTriggerStay2D(contact); break;
			case Event::TriggerExit2D: script.OnTriggerExit2D(contact); break;
			case Event::CollisionEnter3D: script.OnCollisionEnter3D(contact); break;
			case Event::CollisionStay3D: script.OnCollisionStay3D(contact); break;
			case Event::CollisionExit3D: script.OnCollisionExit3D(contact); break;
			case Event::TriggerEnter3D: script.OnTriggerEnter3D(contact); break;
			case Event::TriggerStay3D: script.OnTriggerStay3D(contact); break;
			case Event::TriggerExit3D: script.OnTriggerExit3D(contact); break;
			default: break;
			}
		}
	}

	namespace {
		struct NativeObject {
			std::string Name;
			Scene* Owner = nullptr;
			NativeScript* Instance = nullptr;
			std::unordered_map<std::string, std::string> Fields;
			bool Awake = false;
			bool Enabled = false;
			bool Started = false;
			std::shared_ptr<NativeReloadState> ReloadState;
		};

		std::unordered_map<uint32_t, NativeObject> s_NativeSystems;
		std::unordered_map<uint64_t, NativeObject> s_NativeAssets;
		std::unordered_map<std::string, NativeScript*> s_NativeWindows;

		void SendSystemEvent(NativeObject& object, ScriptHostEvent event) {
			if (!object.Instance) return;
			std::optional<ScriptSceneScope> scope;
			if (object.Owner) scope.emplace(*object.Owner);
			try { InvokeNativeEvent(*object.Instance, event); }
			catch (...) { FNK_CORE_ERROR_TAG("ScriptSystem", "Native system failed in event {}", int(event)); }
		}

		void RestoreObject(NativeObject& object) {
			auto& host = ScriptSystem::GetNativeHost();
			object.Instance = host.CreateInstance(object.Name, entt::null, object.Owner);
			if (!object.Instance) return;
			for (const auto& [key, value] : object.Fields) host.SetFieldValue(object.Instance, key, value);
		}
	}

	NativeScript* LoadNativeDataAsset(uint64_t guid) {
		if (!DataAssetManager::Load(guid)) return nullptr;
		auto it = s_NativeAssets.find(guid);
		return it == s_NativeAssets.end() ? nullptr : it->second.Instance;
	}

	std::shared_ptr<NativeReloadState> ScriptSystemInternal::CaptureNativeReloadState(const NativeScript& script, const std::string& name) {
		auto state = std::make_shared<NativeReloadState>();
		try {
			script.CaptureReloadState(*state);
			state->Version = script.GetReloadStateVersion();
			if (!state->IsEmpty()) return state;
		}
		catch (const std::exception& e) {
			FNK_ERROR_TAG("ScriptSystem", "'{}' failed in CaptureReloadState and restarts without its state: {}", name, e.what());
		}
		catch (...) {
			FNK_ERROR_TAG("ScriptSystem", "'{}' failed in CaptureReloadState and restarts without its state", name);
		}
		return nullptr;
	}

	void ScriptSystemInternal::RestoreNativeReloadState(NativeScript& script, const std::string& name, NativeReloadState& state) {
		if (const uint32_t version = script.GetReloadStateVersion(); version != state.Version) {
			FNK_WARN_TAG("ScriptSystem", "'{}' starts fresh: its reload state has version {}, the new build expects {}", name, state.Version, version);
			return;
		}
		script.RestoreReloadState(state);
		if (const std::string unread = state.GetUnreadKeys(); !unread.empty())
			FNK_WARN_TAG("ScriptSystem", "'{}' did not restore these reload values (unread, or their type changed): {}", name, unread);
	}

	void ScriptSystemInternal::PrepareNativeObjectReload() {
		s_NativeWindows.clear();
		for (auto& [id, object] : s_NativeSystems)
			if (object.Instance && object.Started) object.ReloadState = CaptureNativeReloadState(*object.Instance, object.Name);
		std::vector<uint32_t> enabled;
		for (const auto& [id, object] : s_NativeSystems) if (object.Enabled) enabled.push_back(id);
		for (auto id : enabled) {
			if (auto it = s_NativeSystems.find(id); it != s_NativeSystems.end())
				SendSystemEvent(it->second, ScriptHostEvent::Disable);
		}
		for (auto& [id, object] : s_NativeSystems) object.Instance = nullptr;
		for (auto& [id, object] : s_NativeAssets) object.Instance = nullptr;
	}

	void ScriptSystemInternal::RestoreNativeObjects() {
		for (auto& [id, object] : s_NativeAssets) RestoreObject(object);
		std::vector<uint32_t> handles;
		for (auto& [id, object] : s_NativeSystems) {
			RestoreObject(object);
			handles.push_back(id);
		}
		for (auto event : { ScriptHostEvent::Awake, ScriptHostEvent::Enable, ScriptHostEvent::Start }) {
			for (auto id : handles) {
				auto it = s_NativeSystems.find(id);
				if (it == s_NativeSystems.end()) continue;
				auto& object = it->second;
				if (event == ScriptHostEvent::Awake ? object.Awake : event == ScriptHostEvent::Enable ? object.Enabled : object.Started)
					SendSystemEvent(object, event);
			}
		}
		for (auto id : handles) {
			auto it = s_NativeSystems.find(id);
			if (it == s_NativeSystems.end()) continue;
			const auto state = std::exchange(it->second.ReloadState, nullptr);
			if (!state || !it->second.Instance) continue;
			const std::string name = it->second.Name;
			std::optional<ScriptSceneScope> scope;
			if (it->second.Owner) scope.emplace(*it->second.Owner);
			try { RestoreNativeReloadState(*it->second.Instance, name, *state); }
			catch (...) { FNK_CORE_ERROR_TAG("ScriptSystem", "Native system '{}' failed in RestoreReloadState", name); }
		}
	}

	class NativeScriptLanguageHost final : public ScriptLanguageHost {
		using Batch = std::vector<std::pair<EntityHandle, NativeScript*>>;
		std::vector<Batch> m_Created;

		static ScriptInstance* Invoke(Scene& scene, EntityHandle entity, ScriptInstance& instance, ScriptHostEvent event,
			const ScriptHostContact& contact = {}) {
			auto* native = instance.GetNativePtr();
			if (!native) return nullptr;
			std::string error;
			const bool ok = TryInvokeNativeScript(instance, NativeEventName(event), [&] { InvokeNativeEvent(*native, event, contact); }, &error);
			auto* live = FindNativeScriptInstance(scene, entity, native);
			if (!ok && live) {
				FaultNativeScript(scene, *live, std::move(error));
				return nullptr;
			}
			return live;
		}

		static ScriptInstance* Enable(Scene& scene, EntityHandle entity, ScriptInstance& instance) {
			if (instance.HasEnabled() || scene.HasComponent<DisabledTag>(entity)) return &instance;
			instance.MarkEnabled();
			return Invoke(scene, entity, instance, ScriptHostEvent::Enable);
		}

	public:
		ScriptType GetScriptType() const override { return ScriptType::Native; }
		// Native scripts need no script language module.
		std::optional<EngineModule> GetModule() const override { return std::nullopt; }
		bool AdoptsUnknownScripts() const override { return true; }

		void StartProject(ScriptSystem& system) override { ScriptSystem::StartNativeProject(&system); }
		void TeardownScene(Scene& scene) override { ScriptSystem::TeardownNativeScripts(scene); }
		void Shutdown() override {
			m_Created.clear();
			s_NativeSystems.clear();
			s_NativeWindows.clear();
			s_NativeAssets.clear();
			ScriptSystem::ShutdownNative();
		}

		bool IsSystemAsset(const std::string& name, bool global) override {
			return name.starts_with(global ? "cpp:global:" : "cpp:scene:") && ScriptSystem::GetNativeHost().HasClass(name);
		}

		uint32_t CreateSystem(const std::string& name, Scene* owner, bool global) override {
			if ((!global && !owner) || !IsSystemAsset(name, global)) return 0;
			NativeObject object;
			object.Name = name;
			object.Owner = owner;
			RestoreObject(object);
			if (!object.Instance) return 0;
			static uint32_t next = 0xc0000000u;
			while (s_NativeSystems.contains(next)) next = 0xc0000000u | (next + 1);
			const uint32_t id = next;
			next = 0xc0000000u | (next + 1);
			s_NativeSystems.emplace(id, std::move(object));
			return id;
		}

		bool OwnsSystemHandle(uint32_t handle) const override { return s_NativeSystems.contains(handle); }

		void InvokeSystem(uint32_t handle, ScriptHostEvent event, Scene*, const ScriptHostEventData&) override {
			auto it = s_NativeSystems.find(handle);
			if (it == s_NativeSystems.end()) return;
			auto& object = it->second;
			if (event == ScriptHostEvent::Awake) object.Awake = true;
			if (event == ScriptHostEvent::Enable || event == ScriptHostEvent::Disable) object.Enabled = event == ScriptHostEvent::Enable;
			if (event == ScriptHostEvent::Start) object.Started = true;
			// DestroyInstance owns OnDestroy, including when a system is released without a Destroy event.
			SendSystemEvent(object, event);
		}

		void ReleaseSystem(uint32_t handle) override {
			auto node = s_NativeSystems.extract(handle);
			if (node) ScriptSystem::GetNativeHost().DestroyInstance(node.mapped().Instance);
		}

		void BroadcastSystems(ScriptHostEvent event) override {
			std::vector<uint32_t> handles;
			for (const auto& [id, object] : s_NativeSystems) if (object.Enabled) handles.push_back(id);
			for (auto id : handles) InvokeSystem(id, event, nullptr, {});
		}

		const char* SystemFields(uint32_t handle) override {
			static thread_local std::string json;
			auto& object = s_NativeSystems.at(handle);
			json = ScriptSystem::GetNativeHost().FieldJson(object.Name, object.Instance);
			return json.c_str();
		}

		static void SetField(NativeObject& object, const char* name, const char* value) {
			if (name && value && ScriptSystem::GetNativeHost().SetFieldValue(object.Instance, name, value))
				object.Fields[name] = value;
		}

		void SetSystemField(uint32_t handle, const char* name, const char* value) override {
			SetField(s_NativeSystems.at(handle), name, value);
		}

		bool OwnsTypeName(std::string_view type) const override { return type.starts_with("cpp:data:") || type.starts_with("cpp:window:"); }
		bool HasDataAssetClass(const std::string& name) override { return name.starts_with("cpp:data:") && ScriptSystem::GetNativeHost().HasClass(name); }
		bool HasDataAsset(uint64_t guid) override { return s_NativeAssets.contains(guid); }

		bool CreateDataAsset(const std::string& name, uint64_t guid) override {
			if (!guid || !HasDataAssetClass(name)) return false;
			NativeObject object;
			object.Name = name;
			RestoreObject(object);
			if (!object.Instance) return false;
			DestroyDataAsset(guid);
			s_NativeAssets.emplace(guid, std::move(object));
			return true;
		}

		void DestroyDataAsset(uint64_t guid) override {
			auto node = s_NativeAssets.extract(guid);
			if (node) ScriptSystem::GetNativeHost().DestroyInstance(node.mapped().Instance);
		}

		std::string GetDataAssetFields(uint64_t guid) override {
			auto& object = s_NativeAssets.at(guid);
			return ScriptSystem::GetNativeHost().FieldJson(object.Name, object.Instance);
		}

		void SetDataAssetField(uint64_t guid, const char* name, const char* value) override {
			SetField(s_NativeAssets.at(guid), name, value);
		}

		static std::string AppendTypes(const std::string& types, std::string_view prefix) {
			Json::Value rows;
			if (!Json::TryParse(types, rows) || !rows.IsArray()) rows = Json::Value::MakeArray();
			for (const auto& name : ScriptSystem::GetNativeHost().RegisteredClasses(prefix)) {
				auto row = Json::Value::MakeObject();
				row.AddMember("type", name);
				row.AddMember("menu", name.substr(prefix.size()));
				if (prefix == "cpp:window:") row.AddMember("title", name.substr(prefix.size()));
				rows.Append(std::move(row));
			}
			return Json::Stringify(rows);
		}

		std::string AppendDataAssetTypes(const std::string& types) override { return AppendTypes(types, "cpp:data:"); }
		std::string AppendEditorWindowTypes(const std::string& types) override { return AppendTypes(types, "cpp:window:"); }

		int DrawEditorWindow(std::string_view typeName) override {
			const auto* gui = ScriptEditorGui::GetBackend();
			if (!gui || !typeName.starts_with("cpp:window:")) return 0;
			const std::string name(typeName);
			auto& host = ScriptSystem::GetNativeHost();
			auto it = s_NativeWindows.find(name);
			if (it == s_NativeWindows.end()) {
				auto* script = host.CreateInstance(name, entt::null, nullptr);
				if (!script) return 0;
				it = s_NativeWindows.emplace(name, script).first;
			}
			auto* window = dynamic_cast<NativeEditorWindow*>(it->second);
			if (!window) return 0;
			try { window->OnGUI(*gui); }
			catch (...) {
				FNK_CORE_ERROR_TAG("ScriptSystem", "Native editor window '{}' threw during OnGUI", name);
				return -1;
			}
			return 1;
		}

		void CloseEditorWindow(std::string_view typeName) override {
			auto node = s_NativeWindows.extract(std::string(typeName));
			if (node) ScriptSystem::GetNativeHost().DestroyInstance(node.mapped());
		}

		void PumpCoroutines(bool fixed, float deltaTime) override {
			ScriptSystem::GetNativeHost().PumpCoroutines(fixed, deltaTime);
		}

		void PollSourceChanges(ScriptSystem&) override { ScriptSystem::m_NativeWatcher.Poll(1.0f); }
		void FinishRebuilds(ScriptSystem& system) override { ScriptSystem::FinishNativeRebuild(&system); }
		void RequestRebuild(ScriptSystem& system) override { system.RebuildAndReloadNativeScripts(); }
		bool HasPendingRebuild() const override { return ScriptSystem::m_NativeRebuildTask != nullptr; }
		std::optional<std::chrono::steady_clock::time_point> GetRunningRebuildStart() const override {
			if (!IsTaskRunning(ScriptSystem::m_NativeRebuildTask)) return std::nullopt;
			return ScriptSystem::m_NativeRebuildTask->StartedAt;
		}
		std::string RebuildErrors() override { return ScriptSystem::m_NativeRebuildError; }

		bool TryCreateInstance(Scene& scene, EntityHandle entity, ScriptInstance& instance) override {
			const ScriptType scriptType = instance.GetType();
			if (scriptType != ScriptType::Native && scriptType != ScriptType::Unknown) return false;
			if (IsTaskRunning(ScriptSystem::m_NativeRebuildTask) || !ScriptSystem::m_NativeHost.IsLoaded()) return false;
			if (ScriptSystem::GetNativeScriptFault(instance)) return false;
			NativeScript* native = ScriptSystem::m_NativeHost.CreateInstance(instance.GetClassName(), entity, &scene);
			if (native) {
				instance.SetNativePtr(native);
				instance.SetCallbackMask(native->GetCallbackMask());
			}
			return instance.HasAnyInstance();
		}

		void OnInstanceCreated(Scene& scene, EntityHandle entity, ScriptComponent& scripts, ScriptInstance*& instance) override {
			ApplyPendingFieldValues(scripts, *instance);
			instance = Invoke(scene, entity, *instance, ScriptHostEvent::Awake);
			if (instance) instance = Enable(scene, entity, *instance);
		}

		void Dispatch(ScriptInstance& ref, EntityHandle entity, ScriptHostEvent event, const ScriptHostContact& contact) override {
			auto* scene = ScriptContext::GetScene();
			if (!scene || !ref.HasNativeInstance() || !ref.HasEnabled() || IsTaskRunning(ScriptSystem::m_NativeRebuildTask)) return;
			ScriptInstance* instance = &ref;
			if (event == ScriptHostEvent::Update && !instance->HasStarted()) {
				instance->MarkStarted();
				instance = Invoke(*scene, entity, *instance, ScriptHostEvent::Start);
				if (!instance) return;
				if (const auto state = instance->TakeReloadState()) {
					auto* started = instance->GetNativePtr();
					const std::string name = instance->GetClassName();
					std::string error;
					const bool ok = TryInvokeNativeScript(*instance, "RestoreReloadState",
						[&] { ScriptSystemInternal::RestoreNativeReloadState(*started, name, *state); }, &error);
					instance = FindNativeScriptInstance(*scene, entity, started);
					if (!ok && instance) FaultNativeScript(*scene, *instance, std::move(error));
					if (!ok || !instance) return;
				}
				if (!instance->HasEnabled()) return;
			}
			if (event == ScriptHostEvent::Update && !(instance->GetCallbackMask() & ScriptCallback_Update)) return;
			if (event == ScriptHostEvent::FixedUpdate && !(instance->GetCallbackMask() & ScriptCallback_FixedUpdate)) return;
			// A successful frame callback needs no second lookup in the entity's script list.
			auto* native = instance->GetNativePtr();
			std::string error;
			if (!TryInvokeNativeScript(*instance, NativeEventName(event), [&] { InvokeNativeEvent(*native, event, contact); }, &error)) {
				if (auto* live = FindNativeScriptInstance(*scene, entity, native))
					FaultNativeScript(*scene, *live, std::move(error));
			}
		}

		void SetInstanceEnabled(Scene& scene, EntityHandle entity, ScriptComponent& scripts, ScriptInstance& instance,
			bool enabled, bool createMissing) override {
			if (createMissing && !instance.HasAnyInstance() && TryCreateInstance(scene, entity, instance)) {
				instance.Bind(entity);
				auto* live = &instance;
				OnInstanceCreated(scene, entity, scripts, live);
				return;
			}
			if (!instance.HasNativeInstance() || enabled == instance.HasEnabled()) return;
			if (enabled) Enable(scene, entity, instance);
			else {
				instance.MarkDisabled();
				Invoke(scene, entity, instance, ScriptHostEvent::Disable);
			}
		}

		void AwakeScene(Scene& scene, bool) override {
			if (!ScriptSystem::GetNativeHost().IsLoaded() || (Application::IsEditor() && !Application::GetIsPlaying())) return;
			ScriptSceneScope scope(scene);
			CreateInstancesNow(scene, CollectScriptEntities(scene));
			AwakeCreatedInstances(scene);
		}

		void CreateInstancesNow(Scene& scene, std::span<const EntityHandle> entities) override {
			Batch created;
			for (auto entity : entities) {
				ForEachScriptOnEntitySafe(scene, entity, [&](ScriptComponent& scripts, ScriptInstance& instance, size_t) {
					if (!instance.HasAnyInstance() && instance.GetType() == ScriptType::Native && TryCreateInstance(scene, entity, instance)) {
						instance.Bind(entity);
						ApplyPendingFieldValues(scripts, instance);
						created.emplace_back(entity, instance.GetNativePtr());
					}
					return true;
				});
			}
			m_Created.push_back(std::move(created));
		}

		void AwakeCreatedInstances(Scene& scene) override {
			if (m_Created.empty()) return;
			Batch created = std::move(m_Created.back());
			m_Created.pop_back();
			for (auto [entity, native] : created) {
				if (auto* live = FindNativeScriptInstance(scene, entity, native)) Invoke(scene, entity, *live, ScriptHostEvent::Awake);
			}
			for (auto [entity, native] : created) {
				if (auto* live = FindNativeScriptInstance(scene, entity, native)) Enable(scene, entity, *live);
			}
		}

		std::function<void(Scene&, EntityHandle)> PrepareRemoval(const ScriptInstance& instance) override {
			const NativeScriptTeardownState state = CaptureNativeTeardownState(instance);
			return [state](Scene& scene, EntityHandle) { InvokeNativeScriptTeardown(scene, state, ScriptSystem::m_NativeHost); };
		}
	};

	ScriptLanguageHost& GetManagedScriptLanguageHost() {
		static ManagedScriptLanguageHost host;
		return host;
	}

	ScriptLanguageHost& GetNativeScriptLanguageHost() {
		static NativeScriptLanguageHost host;
		return host;
	}
} // namespace Funke
