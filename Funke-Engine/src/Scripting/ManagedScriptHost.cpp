#include "pch.hpp"
// The C# language host: starts the runtime and the game assembly, recompiles changed scripts, and drives the managed
// instance behind each ScriptInstance. Left out of a build without C# (EngineModules.json).
#include "Scripting/ScriptBuiltInHosts.hpp"
#include "Scripting/ScriptBuiltInHostsInternal.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Scripting/ScriptContext.hpp"
#include "Scripting/ScriptSystemInternal.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ManagedScriptCompiler.hpp"
#include "Scripting/ScriptCoreArtifact.hpp"
#include "Scripting/ScriptLanguageComponents.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Core/Application.hpp"
#include "Core/EngineModules.hpp"
#include "Core/Log.hpp"
#include "Scene/Scene.hpp"
#if FUNKE_WITH_PHYSICS2D
#include "Physics/ContactEventDiagnostics.hpp"
#endif
#if FUNKE_WITH_PHYSICS3D
#include "Physics3D/PhysicsWorld3D.hpp"
#endif
#include "Project/FunkeBuildProfile.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/PackageAssemblyCopies.hpp"
#include "Project/ProjectManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/FileWatcher.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/PrefabTemplateCache.hpp"
#include "Utils/Process.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <optional>
#include <sstream>
#include <string>

namespace Funke {
	using namespace ScriptSystemInternal;
	using ScriptProcessTasks::LaunchTask;
	using ScriptProcessTasks::TryTakeTaskResult;

	namespace {
		std::vector<std::string> GetManagedWatchPatterns()
		{
			return {
				".cs",
				".csproj",
				".props",
				".targets",
				".sln",
				"global.json"
			};
		}

		std::vector<std::string> BuildManagedWatchTargets(
			const std::filesystem::path& scriptsDirectory,
			const std::filesystem::path& projectFile,
			const std::filesystem::path& solutionFile = {})
		{
			std::vector<std::string> targets;
			auto appendTarget = [&targets](const std::filesystem::path& path) {
				if (!path.empty()) {
					targets.push_back(Path::ToUtf8(path));
				}
			};

			appendTarget(scriptsDirectory);
			appendTarget(projectFile);
			appendTarget(solutionFile);

			const std::filesystem::path projectRoot = projectFile.parent_path();
			if (!projectRoot.empty()) {
				appendTarget(projectRoot / "Directory.Build.props");
				appendTarget(projectRoot / "Directory.Build.targets");
			}

			return targets;
		}

		// The Funke-ScriptCore copied next to the game assembly is older than the project's package copy: the engine
		// was rebuilt or updated since the game was last compiled. Loading that assembly is refused ("changed on
		// disk"), and the editor used to stay without scripts until the first script edit; it recompiles instead.
		bool ScriptCoreCopyIsStale(const std::filesystem::path& userAssembly)
		{
			const FunkeProject* project = ProjectManager::GetCurrentProject();
			if (!project || project->PackagesDirectory.empty() || userAssembly.empty()) return false;
			const std::filesystem::path packaged = Path::FromUtf8(project->PackagesDirectory) / "Funke-ScriptCore" / ScriptCoreArtifact::DllFilename;
			const std::filesystem::path beside = userAssembly.parent_path() / ScriptCoreArtifact::DllFilename;
			std::error_code ec;
			if (!std::filesystem::exists(packaged, ec) || !std::filesystem::exists(beside, ec)) return false;
			const auto packagedTime = std::filesystem::last_write_time(packaged, ec);
			if (ec) return false;
			const auto besideTime = std::filesystem::last_write_time(beside, ec);
			return !ec && packagedTime > besideTime;
		}

		// A package rebuilt since the last compile left its old Pkg.*.dll beside the game assembly, which loads it from
		// there. The recompile deploys the new one (the compiler's copy-local step).
		bool PackageAssemblyCopiesAreStale(const std::filesystem::path& userAssembly)
		{
			const FunkeProject* project = ProjectManager::GetCurrentProject();
			if (!project || userAssembly.empty()) return false;
			const auto stale = PackageAssemblyCopies::FindStale(project->RootDirectory, userAssembly.parent_path(),
				FunkeProject::GetActiveBuildConfiguration());
			if (stale.empty()) return false;
			// Startup asks twice (before loading the assembly, then to start the rebuild).
			static std::filesystem::file_time_type s_Reported{};
			std::error_code ec;
			const auto sourceTime = std::filesystem::last_write_time(stale.front().Source, ec);
			if (ec || sourceTime != s_Reported) {
				s_Reported = sourceTime;
				FNK_INFO_TAG("ScriptSystem", "{} differs from its package build; rebuilding the C# scripts",
					Path::ToUtf8(stale.front().Destination.filename()));
			}
			return true;
		}

		// "<assembly>.defines" holds the C# defines the editor built that assembly with.
		std::string ReadScriptDefinesStamp(const std::string& assemblyPath)
		{
			if (assemblyPath.empty()) return {};
			const std::string stampPath = assemblyPath + ".defines";
			return File::Exists(stampPath) ? File::ReadAllText(stampPath) : std::string();
		}

		void WriteScriptDefinesStamp(const std::string& assemblyPath, const std::string& defines)
		{
			if (assemblyPath.empty() || defines.empty()) return;
			if (!File::WriteAllText(assemblyPath + ".defines", defines)) {
				FNK_WARN_TAG("ScriptSystem", "Could not write the script defines stamp next to '{}'.", assemblyPath);
			}
		}

		// The refusal ReloadProgram reported last. A later successful reload clears only that one,
		// so a compiler error from the last build still blocks Play.
		std::string s_ManagedReloadError;

		void InvokeStart(uint32_t handle)
		{
			const ManagedCallbacks& callbacks = ScriptEngine::GetCallbacks();
			if (handle == 0 || !callbacks.InvokeStart) return;
			callbacks.InvokeStart(static_cast<int32_t>(handle));
		}

		void InvokeUpdate(uint32_t handle)
		{
			const ManagedCallbacks& callbacks = ScriptEngine::GetCallbacks();
			if (handle == 0 || !callbacks.InvokeUpdate) return;
			callbacks.InvokeUpdate(static_cast<int32_t>(handle));
		}

		void InvokeOnEnable(uint32_t handle)
		{
			const ManagedCallbacks& callbacks = ScriptEngine::GetCallbacks();
			if (handle == 0 || !callbacks.InvokeOnEnable) return;
			callbacks.InvokeOnEnable(static_cast<int32_t>(handle));
		}

		void InvokeFixedUpdate(uint32_t handle)
		{
			const ManagedCallbacks& callbacks = ScriptEngine::GetCallbacks();
			if (handle == 0 || !callbacks.InvokeFixedUpdate) return;
			callbacks.InvokeFixedUpdate(static_cast<int32_t>(handle));
		}

		void InvokeCollisionEnter2D(uint32_t handle, uint64_t selfEntityID, uint64_t otherEntityID, uint64_t entityAID, uint64_t entityBID, float contactPointX, float contactPointY, uint64_t selfColliderID, uint64_t otherColliderID)
		{
			const ManagedCallbacks& callbacks = ScriptEngine::GetCallbacks();
			if (handle == 0 || !callbacks.InvokeCollisionEnter2D) return;
			callbacks.InvokeCollisionEnter2D(static_cast<int32_t>(handle), selfEntityID, otherEntityID, entityAID, entityBID, contactPointX, contactPointY, selfColliderID, otherColliderID);
		}

		void InvokeCollisionStay2D(uint32_t handle, uint64_t selfEntityID, uint64_t otherEntityID, uint64_t entityAID, uint64_t entityBID, float contactPointX, float contactPointY, uint64_t selfColliderID, uint64_t otherColliderID)
		{
			const ManagedCallbacks& callbacks = ScriptEngine::GetCallbacks();
			if (handle == 0 || !callbacks.InvokeCollisionStay2D) return;
			callbacks.InvokeCollisionStay2D(static_cast<int32_t>(handle), selfEntityID, otherEntityID, entityAID, entityBID, contactPointX, contactPointY, selfColliderID, otherColliderID);
		}

		void InvokeCollisionExit2D(uint32_t handle, uint64_t selfEntityID, uint64_t otherEntityID, uint64_t entityAID, uint64_t entityBID, float contactPointX, float contactPointY, uint64_t selfColliderID, uint64_t otherColliderID)
		{
			const ManagedCallbacks& callbacks = ScriptEngine::GetCallbacks();
			if (handle == 0 || !callbacks.InvokeCollisionExit2D) return;
			callbacks.InvokeCollisionExit2D(static_cast<int32_t>(handle), selfEntityID, otherEntityID, entityAID, entityBID, contactPointX, contactPointY, selfColliderID, otherColliderID);
		}

		void InvokeTrigger2D(uint32_t handle, int32_t phase, uint64_t selfEntityID, uint64_t otherEntityID, uint64_t entityAID, uint64_t entityBID, uint64_t selfColliderID, uint64_t otherColliderID)
		{
			const ManagedCallbacks& callbacks = ScriptEngine::GetCallbacks();
			if (handle == 0 || !callbacks.InvokeTrigger2D) return;
			callbacks.InvokeTrigger2D(static_cast<int32_t>(handle), phase, selfEntityID, otherEntityID, entityAID, entityBID, selfColliderID, otherColliderID);
		}

		void InvokeCollision3D(uint32_t handle, int32_t phase, bool isTrigger, uint64_t selfEntityID, uint64_t otherEntityID, const Vec3& contactPoint, const Vec3& normal, const Vec3& relativeVelocity)
		{
			const ManagedCallbacks& callbacks = ScriptEngine::GetCallbacks();
			if (handle == 0 || !callbacks.InvokeCollision3D) return;
			callbacks.InvokeCollision3D(static_cast<int32_t>(handle), phase, isTrigger ? 1 : 0, selfEntityID, otherEntityID,
				contactPoint.x, contactPoint.y, contactPoint.z, normal.x, normal.y, normal.z,
				relativeVelocity.x, relativeVelocity.y, relativeVelocity.z);
		}

		// False when the instance's class does not override `callback` (a ScriptCallback bit), so the call can be skipped.
		bool WantsCallback(ScriptInstance& instance, uint32_t callback)
		{
			uint32_t mask = instance.GetCallbackMask();
			if (mask == ScriptInstance::k_CallbackMaskUnknown) {
				const ManagedCallbacks& callbacks = ScriptEngine::GetCallbacks();
				if (!ScriptEngine::IsInitialized() || !callbacks.GetScriptCallbackMask || !instance.HasManagedInstance()) return true;
				mask = static_cast<uint32_t>(callbacks.GetScriptCallbackMask(static_cast<int32_t>(instance.GetGCHandle())));
				instance.SetCallbackMask(mask);
			}
			return (mask & callback) != 0;
		}

		struct ManagedScriptTeardownState {
			uint32_t Handle = 0;
			bool WasEnabled = false;
		};

		ManagedScriptTeardownState CaptureManagedTeardownState(const ScriptInstance& instance)
		{
			return {
				instance.GetGCHandle(),
				instance.HasEnabled()
			};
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

		struct CreatedInstance { EntityHandle Entity; uint32_t Handle; };
	}

	// Each C# ScriptInstance addresses its managed object through a GC handle.
	class ManagedScriptHost final : public ScriptLanguageHost {
	public:
		ScriptType GetScriptType() const override { return ScriptType::Managed; }
		std::optional<EngineModule> GetModule() const override { return EngineModule::CSharp; }
		bool AdoptsUnknownScripts() const override { return true; }

		void PrewarmRuntime() override;
		bool PreloadProgram() override;
		void StartRuntime(Scene&) override { StartManagedRuntime(); }
		void StartProject(ScriptSystem&) override { StartManagedProject(); }
		void AwakeScene(Scene& scene, bool firstScene) override { AwakeManagedScene(scene, firstScene); }
		void AwakeDeferredScripts(Scene& scene) override {
			if (ScriptEngine::IsInitialized() && ScriptEngine::TakeDeferredInstances()) CreateAndAwakeManagedSceneScripts(scene);
		}
		void TeardownScene(Scene& scene) override {
			if (ScriptEngine::IsInitialized()) TeardownManagedScripts(scene);
		}
		void Shutdown() override { ShutdownManaged(); }

		void PollSourceChanges(ScriptSystem&) override {
			m_ScriptWatcher.Poll(1.0f);
			PollScriptDefines();
		}
		void FinishRebuilds(ScriptSystem&) override { FinishManagedRebuild(); }
		void RequestRebuild(ScriptSystem&) override { RebuildAndReload(); }
		bool ReloadProgram() override;
		bool HasPendingRebuild() const override { return m_RebuildTask != nullptr; }
		std::optional<std::chrono::steady_clock::time_point> GetRunningRebuildStart() const override {
			if (!IsTaskRunning(m_RebuildTask)) return std::nullopt;
			return m_RebuildTask->StartedAt;
		}
		std::string RebuildErrors() override { return m_ManagedRebuildError; }
		std::string RebuildWarnings() override { return m_ManagedRebuildWarnings; }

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
					InvokeOnEnable(handle);
					instance = FindManagedScriptInstance(*scene, entity, handle);
					if (!instance) return;
				}

				if (!instance->HasStarted())
				{
					instance->MarkStarted();
					InvokeStart(handle);
					instance = FindManagedScriptInstance(*scene, entity, handle);
					if (!instance) return;
#if FUNKE_WITH_PHYSICS2D
					// Once per instance. An unknown mask claims every callback and would warn for scripts without one.
					if (WantsCallback(*instance, ScriptCallback_Collision2D)
						&& instance->GetCallbackMask() != ScriptInstance::k_CallbackMaskUnknown) {
						ContactEventDiagnostics::WarnIfCollisionCallbacksCannotFire(*scene, entity, instance->GetClassName());
					}
#endif
				}
				if (WantsCallback(*instance, ScriptCallback_Update)) InvokeUpdate(handle);
				return;
			}
			if (event == Event::FixedUpdate) {
				if (!ScriptEngine::IsInitialized() || !instance->HasManagedInstance()) return;
				if (WantsCallback(*instance, ScriptCallback_FixedUpdate)) InvokeFixedUpdate(instance->GetGCHandle());
				return;
			}
#if FUNKE_WITH_PHYSICS2D
			if (event >= Event::CollisionEnter2D && event <= Event::TriggerExit2D) {
				if (!instance->HasManagedInstance() || !instance->HasEnabled()) {
					return;
				}
				const bool isTrigger = event >= Event::TriggerEnter2D;
				const int phase = static_cast<int>(event) - static_cast<int>(isTrigger ? Event::TriggerEnter2D : Event::CollisionEnter2D);
				if (phase == 1 && !WantsCallback(*instance,
					isTrigger ? ScriptCallback_TriggerStay2D : ScriptCallback_CollisionStay2D)) {
					return;
				}

				if (isTrigger) {
					InvokeTrigger2D(instance->GetGCHandle(), static_cast<int32_t>(phase), contact.Self, contact.Other, contact.A, contact.B, contact.SelfCollider, contact.OtherCollider);
					return;
				}

				switch (phase) {
				case 0:
					InvokeCollisionEnter2D(instance->GetGCHandle(), contact.Self, contact.Other, contact.A, contact.B, contact.X, contact.Y, contact.SelfCollider, contact.OtherCollider);
					break;
				case 1:
					InvokeCollisionStay2D(instance->GetGCHandle(), contact.Self, contact.Other, contact.A, contact.B, contact.X, contact.Y, contact.SelfCollider, contact.OtherCollider);
					break;
				case 2:
					InvokeCollisionExit2D(instance->GetGCHandle(), contact.Self, contact.Other, contact.A, contact.B, contact.X, contact.Y, contact.SelfCollider, contact.OtherCollider);
					break;
				}
				return;
			}
#endif
#if FUNKE_WITH_PHYSICS3D
			if (event >= Event::CollisionEnter3D && event <= Event::TriggerExit3D) {
				const bool isTrigger = event >= Event::TriggerEnter3D;
				const int phase = static_cast<int>(event) - static_cast<int>(isTrigger ? Event::TriggerEnter3D : Event::CollisionEnter3D);
				const bool skipStay = phase == static_cast<int>(CollisionPhase3D::Stay) && !WantsCallback(*instance,
					isTrigger ? ScriptCallback_TriggerStay3D : ScriptCallback_CollisionStay3D);
				if (instance->HasManagedInstance() && instance->HasEnabled() && !skipStay) {
					InvokeCollision3D(instance->GetGCHandle(), static_cast<int32_t>(phase), isTrigger,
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
					InvokeOnEnable(created);
				}
				return;
			}
			if (!instance.HasManagedInstance()) {
				return;
			}

			const uint32_t handle = instance.GetGCHandle();
			if (enabled && !instance.HasEnabled()) {
				instance.MarkEnabled();
				InvokeOnEnable(handle);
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
			m_Created.clear();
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
						m_Created.push_back({ entity, handle });
					}
					return true;
				});
			}
		}

		void AwakeCreatedInstances(Scene& scene) override {
			// User code below can instantiate again, which refills the list: work on this batch only.
			const std::vector<CreatedInstance> created = std::move(m_Created);
			m_Created.clear();
			// Re-find each instance after user code (setters, OnAwake) ran: it may have added scripts or destroyed entities.
			for (const CreatedInstance& c : created) {
				if (ScriptInstance* instance = FindManagedScriptInstance(scene, c.Entity, c.Handle)) {
					ApplyPendingFieldValues(scene.GetComponent<ScriptComponent>(c.Entity), *instance);
				}
			}
			for (const CreatedInstance& c : created) {
				if (FindManagedScriptInstance(scene, c.Entity, c.Handle)) {
					ScriptEngine::InvokeAwake(c.Handle);
				}
			}
			for (const CreatedInstance& c : created) {
				if (!scene.IsValid(c.Entity) || scene.HasComponent<DisabledTag>(c.Entity)) continue;
				ScriptInstance* live = FindManagedScriptInstance(scene, c.Entity, c.Handle);
				if (live && !live->HasEnabled()) {
					live->MarkEnabled();
					InvokeOnEnable(c.Handle);
				}
			}
		}

	private:
		void StartManagedRuntime();
		void LoadManagedProgram();
		void StartManagedProject();
		void AwakeManagedScene(Scene& scene, bool firstScene);
		void TeardownManagedScripts(Scene& scene);
		void FinishManagedRebuild();
		void ShutdownManaged();
		void RebuildAndReload(const std::vector<std::string>* changedPaths = nullptr);
		// Editor: rebuilds when the C# defines change (another build profile platform, profile or custom defines).
		void PollScriptDefines();

		std::string m_CoreAssemblyPath;
		std::string m_UserAssemblyPath;
		std::string m_SandboxProjectPath;
		std::string m_ManagedBuildOutputPath;
		FileWatcher m_ScriptWatcher;
		std::shared_ptr<ScriptSystemProcessTaskState> m_RebuildTask;
		bool m_RebuildQueued = false;
		std::vector<std::string> m_ManagedChangedPaths;
		bool m_ManagedSourceRescanRequired = false;
		std::string m_ManagedRebuildError;
		std::string m_ManagedRebuildWarnings;
		// Defines of the last C# build started (failed ones too, so a broken #if branch is not rebuilt in a loop)
		// and of the one running; the latter goes into the <assembly>.defines stamp when it loads.
		std::string m_ScriptDefines;
		std::string m_BuildingScriptDefines;
		std::chrono::steady_clock::time_point m_LastDefinesPoll{};
		// "Script system initialized" is logged once per process, after every host started.
		bool m_RuntimeJustStarted = false;
		bool m_ProgramPreloaded = false;
		std::vector<CreatedInstance> m_Created;
	};

	bool ManagedScriptHost::ReloadProgram()
	{
		if (!ScriptEngine::IsInitialized()) {
			return false;
		}
		const auto refuse = [this](std::string error) {
			s_ManagedReloadError = error;
			m_ManagedRebuildError = std::move(error);
			return false;
		};
		if (!ScriptEngine::PrepareUserAssembly()) {
			return refuse(ScriptEngine::GetLastAssemblyError());
		}

		if (!ScriptEngine::CaptureReloadState()) {
			ScriptEngine::DiscardPreparedAssembly();
			return refuse("Hot reload capture failed; active instances retained.");
		}

		if (!ScriptEngine::PrepareResourceRelease(false)) {
			ScriptEngine::DiscardPreparedAssembly();
			ScriptEngine::ClearReloadState();
			return refuse("Hot reload refused: script jobs are still running.");
		}

		struct ResumeScriptResources {
			~ResumeScriptResources() { ScriptEngine::ResumeResourceScope(false); }
		} resumeScriptResources;

		// Same order as the hot-reload path in OnPreRender: without the teardown,
		// every ScriptInstance keeps a stale non-zero GC handle after the unload, so
		// Update() never recreates it and all managed scripts silently stop running.
		ForEachLoadedScene([this](Scene& loadedScene) { TeardownManagedScripts(loadedScene); });
		if (!ScriptEngine::ReloadAssemblies()) {
			ScriptEngine::ClearReloadState();
			const bool retained = ScriptEngine::HasUserAssembly();
			if (retained) InitializeRegisteredGlobalSystems();
			const char* error = retained
				? "User assembly could not be reloaded; scripts continue with the previous working assembly."
				: "User assembly could not be reloaded; managed scripts are unavailable until the next successful build.";
			FNK_ERROR_TAG("ScriptSystem", "{}", error);
			return refuse(error);
		}

		if (!s_ManagedReloadError.empty() && m_ManagedRebuildError == s_ManagedReloadError) m_ManagedRebuildError.clear();
		s_ManagedReloadError.clear();
		InitializeRegisteredGlobalSystems();
		PrefabTemplateCache::Get().InvalidateAll();
		FNK_INFO_TAG("ScriptSystem", "User assembly reloaded");
		return true;
	}

	namespace {
		std::filesystem::path FindCoreAssembly()
		{
			const auto exeDir = Path::FromUtf8(Path::ExecutableDir());
			return ScriptCoreArtifact::FindFirstCompleteDll({
				exeDir,
				exeDir / ".." / "Funke-ScriptCore",
			});
		}
	}

	void ManagedScriptHost::PrewarmRuntime()
	{
		// Without a project (Launcher) nothing will need .NET.
		if (!EngineModules::IsActive(EngineModule::CSharp) || !ProjectManager::GetCurrentProject()) return;
		if (const auto core = FindCoreAssembly(); !core.empty()) ScriptEngine::PrewarmRuntime(core);
	}

	bool ManagedScriptHost::PreloadProgram()
	{
		if (!EngineModules::IsActive(EngineModule::CSharp) || ScriptEngine::IsInitialized()) return true;
		if (!ScriptEngine::IsPrewarmFinished()) return false;
		LoadManagedProgram();
		m_ProgramPreloaded = ScriptEngine::IsInitialized();
		return true;
	}

	void ManagedScriptHost::StartManagedRuntime()
	{
		const bool engineWasFreshlyInitialized = m_ProgramPreloaded || !ScriptEngine::IsInitialized();
		m_ProgramPreloaded = false;
		LoadManagedProgram();
		InitializeRegisteredGlobalSystems();
		m_RuntimeJustStarted = engineWasFreshlyInitialized;
	}

	void ManagedScriptHost::LoadManagedProgram()
	{
		auto exeDir = Path::FromUtf8(Path::ExecutableDir());
		FunkeProject* project = ProjectManager::GetCurrentProject();

		if (!ScriptEngine::IsInitialized()) {
			ScriptEngine::Init();
		}

		// A project without the C# module never starts the .NET runtime, compiles or watches C# sources.
		const bool managedScripting = EngineModules::IsActive(EngineModule::CSharp);
		if (!managedScripting) {
			FNK_INFO_TAG("ScriptSystem", "C# scripting is off for this project ({} is not enabled).", EngineModules::k_IdCSharp);
		}

		if (managedScripting && m_CoreAssemblyPath.empty())
		{
			const std::filesystem::path coreAssembly = FindCoreAssembly();
			if (!coreAssembly.empty()) {
				m_CoreAssemblyPath = Path::ToUtf8(coreAssembly);
			}
		}

		if (managedScripting && !ScriptEngine::IsInitialized()) {
			if (!m_CoreAssemblyPath.empty() && std::filesystem::exists(Path::FromUtf8(m_CoreAssemblyPath))) {
				ScriptEngine::LoadCoreAssembly(m_CoreAssemblyPath);
			}
			else {
				// A damaged install used to start with every C# script silently missing.
				static bool s_ReportedMissingCore = false;
				if (!s_ReportedMissingCore) {
					s_ReportedMissingCore = true;
					if (Application::IsEditor()) {
						FNK_ERROR_TAG("ScriptSystem", "{}", ScriptLanguageComponents::GetScriptCoreProblem({}));
					}
					else {
						FNK_ERROR_TAG("ScriptSystem", "C# scripts are disabled: Funke-ScriptCore is missing or incomplete ({}). "
							"It needs Funke-ScriptCore.dll, .runtimeconfig.json and .deps.json; reinstall or re-export the game.",
							m_CoreAssemblyPath.empty() ? Path::ToUtf8(exeDir) : m_CoreAssemblyPath);
					}
				}
			}
		}

		if (managedScripting && m_UserAssemblyPath.empty())
		{
			if (project)
			{
				auto userDll = Path::FromUtf8(project->GetUserAssemblyOutputPath());
				m_UserAssemblyPath = Path::ToUtf8(userDll);
				if (std::filesystem::exists(userDll)) {
					m_UserAssemblyPath = Path::ToUtf8(std::filesystem::canonical(userDll));
				}
				else {
					// Scan bin/<config>/ subdirs: editor and runtime may be built with different configs, so the configured path may miss.
					std::filesystem::path binRoot = Path::FromUtf8(project->RootDirectory) / "bin";
					std::error_code binEc;
					if (std::filesystem::exists(binRoot, binEc) && !binEc) {
						const std::string targetFile = project->Name + ".dll";
						for (const auto& entry : std::filesystem::directory_iterator(binRoot, binEc)) {
							std::error_code itEc;
							if (binEc) { binEc.clear(); break; }
							if (!entry.is_directory(itEc) || itEc) continue;
							const std::filesystem::path candidate = entry.path() / targetFile;
							if (std::filesystem::exists(candidate, itEc) && !itEc) {
								m_UserAssemblyPath = Path::ToUtf8(std::filesystem::canonical(candidate));
								FNK_INFO_TAG("ScriptSystem",
									"User assembly resolved via bin/ scan: {} (configured path '{}' did not exist)",
									m_UserAssemblyPath, Path::ToUtf8(userDll));
								break;
							}
						}
					}
				}
			}
			else
			{
				auto sandboxPath = exeDir / ".." / "Funke-Sandbox" / "Funke-Sandbox.dll";
				m_UserAssemblyPath = Path::ToUtf8(sandboxPath);
				if (std::filesystem::exists(sandboxPath))
					m_UserAssemblyPath = Path::ToUtf8(std::filesystem::canonical(sandboxPath));
			}
		}

		if (managedScripting && !ScriptEngine::HasUserAssembly() && !m_UserAssemblyPath.empty()
			&& std::filesystem::exists(Path::FromUtf8(m_UserAssemblyPath))) {
			// The editor rebuilds an assembly built against an older core (StartManagedProject) instead of loading it.
			if (Application::IsEditor() && ScriptCoreCopyIsStale(Path::FromUtf8(m_UserAssemblyPath))) {
				FNK_INFO_TAG("ScriptSystem", "C# scripts were built against an older Funke-ScriptCore; rebuilding them");
			}
			else if (Application::IsEditor() && PackageAssemblyCopiesAreStale(Path::FromUtf8(m_UserAssemblyPath))) {
				// Loading now would run the old package code until the rebuild finished.
			}
			else {
				ScriptEngine::LoadUserAssembly(m_UserAssemblyPath);
			}
		}
		else if (managedScripting && project && !Application::IsEditor() && !ScriptEngine::HasUserAssembly()) {
			// Exports always ship the compiled game assembly; the editor compiles it after this point.
			static std::string s_ReportedMissingUserAssembly;
			if (s_ReportedMissingUserAssembly != m_UserAssemblyPath) {
				s_ReportedMissingUserAssembly = m_UserAssemblyPath;
				FNK_ERROR_TAG("ScriptSystem", "C# game scripts not found: {}. Scripts in the scenes will not run; "
					"compile the project's scripts or re-export the game.",
					m_UserAssemblyPath.empty() ? Path::ToUtf8(Path::FromUtf8(project->GetUserAssemblyOutputPath())) : m_UserAssemblyPath);
			}
		}
	}

	void ManagedScriptHost::StartManagedProject()
	{
		auto exeDir = Path::FromUtf8(Path::ExecutableDir());
		FunkeProject* project = ProjectManager::GetCurrentProject();
		const bool managedScripting = EngineModules::IsActive(EngineModule::CSharp);
		// Host identity owns editor tooling because Dist also ships an Editor.
		// Without a usable ScriptCore a build could only add a second error to the one that names the missing component.
		const bool canCompile = managedScripting && ScriptEngine::IsInitialized();

		if (project)
		{
			auto scriptsDir = Path::FromUtf8(project->AssetsDirectory);
			auto csproj = Path::FromUtf8(project->CsprojPath);
			if (canCompile && Application::IsEditor() && std::filesystem::exists(csproj))
			{
				std::vector<std::string> managedWatchTargets =
					BuildManagedWatchTargets(scriptsDir, csproj, Path::FromUtf8(project->SlnPath));
				// Not canonical(): it turns a mapped drive into its UNC path, while the output path the compiler
				// must match keeps the drive letter, so every hot reload fell back to a full dotnet build.
				m_SandboxProjectPath = Path::ToUtf8(std::filesystem::absolute(csproj).lexically_normal());
				m_ScriptWatcher.Watch(
					BuildManagedWatchTargets(csproj.parent_path(), csproj, Path::FromUtf8(project->SlnPath)),
					GetManagedWatchPatterns(),
					[this](const std::vector<std::string>& paths) { RebuildAndReload(&paths); });

				// Without a stamp the assembly was built the old way, for the editor's own platform.
				m_ScriptDefines = ReadScriptDefinesStamp(m_UserAssemblyPath);
				if (m_ScriptDefines.empty()) m_ScriptDefines = FunkeProject::BuildManagedDefineConstants("FUNKE_EDITOR", false);
				if (BuildArtifactIsStale(managedWatchTargets, GetManagedWatchPatterns(), Path::FromUtf8(m_UserAssemblyPath))
					|| ScriptCoreCopyIsStale(Path::FromUtf8(m_UserAssemblyPath))
					|| PackageAssemblyCopiesAreStale(Path::FromUtf8(m_UserAssemblyPath))) {
					RebuildAndReload();
				}
				else {
					PollScriptDefines();
				}
			}
		}
		else
		{
			auto sandboxProjectDir = exeDir / ".." / ".." / ".." / "Funke-Sandbox";
			auto sandboxSourceDir = sandboxProjectDir / "Source";
			auto sandboxCsproj = sandboxProjectDir / "Funke-Sandbox.csproj";
			if (canCompile && Application::IsEditor() && std::filesystem::exists(sandboxCsproj))
			{
				std::vector<std::string> managedWatchTargets =
					BuildManagedWatchTargets(sandboxSourceDir, sandboxCsproj);
				m_SandboxProjectPath = Path::ToUtf8(std::filesystem::canonical(sandboxCsproj));
				m_ScriptWatcher.Watch(
					BuildManagedWatchTargets(sandboxProjectDir, sandboxCsproj),
					GetManagedWatchPatterns(),
					[this](const std::vector<std::string>& paths) { RebuildAndReload(&paths); });

				if (BuildArtifactIsStale(managedWatchTargets, GetManagedWatchPatterns(), Path::FromUtf8(m_UserAssemblyPath))) {
					RebuildAndReload();
				}
			}
		}
	}

	void ManagedScriptHost::AwakeManagedScene(Scene& scene, bool firstScene)
	{
		if (firstScene && m_RuntimeJustStarted) {
			FNK_INFO_TAG("ScriptSystem", "Script system initialized");
		}
		// Every scene fires OnAwake here; the C# side guards against a double fire on reload.
		if (!ScriptEngine::IsInitialized()) {
			return;
		}
		const auto restoredCount = ScriptEngine::RestoreDynamicComponentsForScene(scene);
		if (restoredCount > 0) {
			FNK_INFO_TAG("ScriptSystem",
				"Restored {} dynamic component row(s) for scene '{}' before script Awake.",
				restoredCount, scene.GetName());
		}
		CreateAndAwakeManagedSceneScripts(scene);
	}

	void ManagedScriptHost::FinishManagedRebuild()
	{
		Process::Result result;
		if (TryTakeTaskResult(m_RebuildTask, result))
		{
			m_ManagedRebuildError.clear();
			m_ManagedRebuildWarnings.clear();
			result.Output = ManagedScriptCompiler::LimitOutput(result.Output);
			std::istringstream compilerOutput(result.Output);
			std::string diagnostic;
			while (std::getline(compilerOutput, diagnostic)) {
				if (diagnostic.empty()) continue;
				if (diagnostic.find("warning ") != std::string::npos) {
					FNK_WARN_TAG("ScriptCompiler", "{}", diagnostic);
					// MSBuild prints each warning twice (inline and in the summary).
					if (m_ManagedRebuildWarnings.find(diagnostic) == std::string::npos) m_ManagedRebuildWarnings += diagnostic + "\n";
				}
				else if (!result.Succeeded()) {
					FNK_ERROR_TAG("ScriptCompiler", "{}", diagnostic);
				}
				else {
					FNK_INFO_TAG("ScriptCompiler", "{}", diagnostic);
				}
			}
			if (result.Succeeded())
			{
				const std::filesystem::path outputPath = Path::FromUtf8(m_ManagedBuildOutputPath);
				std::error_code outputEc;
				if (m_ManagedBuildOutputPath.empty()
					|| !std::filesystem::is_regular_file(outputPath, outputEc)
					|| outputEc)
				{
					m_ManagedRebuildError = "C# build succeeded, but the assembly was not found: " + m_ManagedBuildOutputPath;
					FNK_ERROR_TAG("ScriptSystem", "C# build succeeded, but assembly was not found at '{}'.", m_ManagedBuildOutputPath);
				}
				else
				{
					const std::filesystem::path canonicalOutput = std::filesystem::canonical(outputPath, outputEc);
					m_UserAssemblyPath = Path::ToUtf8(outputEc ? outputPath : canonicalOutput);
					if (!ScriptEngine::PrepareUserAssembly(m_UserAssemblyPath)) {
						m_ManagedRebuildError = "C# build succeeded, but hot reload was refused: " + ScriptEngine::GetLastAssemblyError();
						FNK_ERROR_TAG("ScriptSystem", "{}", m_ManagedRebuildError);
					}
					else if (!ScriptEngine::CaptureReloadState()) {
						ScriptEngine::DiscardPreparedAssembly();
						m_ManagedRebuildError = "Hot reload capture failed; active instances retained.";
						FNK_ERROR_TAG("ScriptSystem", "{}", m_ManagedRebuildError);
					}
					else if (!ScriptEngine::PrepareResourceRelease(false)) {
						ScriptEngine::DiscardPreparedAssembly();
						ScriptEngine::ClearReloadState();
						m_ManagedRebuildError = "Hot reload refused: script jobs are still running.";
						FNK_ERROR_TAG("ScriptSystem", "{}", m_ManagedRebuildError);
					}
					else {
						struct ResumeScriptResources {
							~ResumeScriptResources() { ScriptEngine::ResumeResourceScope(false); }
						} resumeScriptResources;
						ForEachLoadedScene([this](Scene& loadedScene) { TeardownManagedScripts(loadedScene); });
						if (ScriptEngine::LoadUserAssembly(m_UserAssemblyPath)) {
							InitializeRegisteredGlobalSystems();
							// Managed reload can invalidate cached component layouts.
							PrefabTemplateCache::Get().InvalidateAll();
							if (Application::IsEditor()) WriteScriptDefinesStamp(m_UserAssemblyPath, m_BuildingScriptDefines);
							FNK_INFO_TAG("ScriptSystem", "C# scripts rebuilt and reloaded from '{}'", m_UserAssemblyPath);
						}
						else {
							ScriptEngine::ClearReloadState();
							m_ManagedRebuildError = "C# assembly exchange failed after teardown; running instances were restarted or are unavailable.";
							if (ScriptEngine::HasUserAssembly()) {
								InitializeRegisteredGlobalSystems();
								m_ManagedRebuildError += " Scripts continue with the previous working assembly.";
							}
							FNK_ERROR_TAG("ScriptSystem", "{}", m_ManagedRebuildError);
						}
					}
				}
			}
			else
			{
				m_ManagedRebuildError = result.Output.empty() ? "C# build failed; see the log" : result.Output;
				FNK_ERROR_TAG("ScriptSystem", "C# build failed (exit code {})", result.ExitCode);
			}
			CountCompletedRebuild();

			if (m_RebuildQueued) {
				if (!IsTeardownInProgress()) {
					m_RebuildQueued = false;
					const std::vector<std::string> noNewChanges;
					RebuildAndReload(&noNewChanges);
				}
			}
		}
	}

	void ManagedScriptHost::ShutdownManaged()
	{
		m_ScriptWatcher.Stop();
		AbandonTask(m_RebuildTask, "Managed script rebuild");
		m_ManagedChangedPaths.clear();
		m_ManagedSourceRescanRequired = false;
		m_RebuildQueued = false;

		if (Application::IsShuttingDown() && ScriptEngine::IsInitialized()) {
			ScriptEngine::Shutdown();
		}

		m_CoreAssemblyPath.clear();
		m_UserAssemblyPath.clear();
		m_SandboxProjectPath.clear();
		m_ManagedBuildOutputPath.clear();
		m_ManagedRebuildError.clear();
		m_Created.clear();
	}

	void ManagedScriptHost::PollScriptDefines()
	{
		if (!Application::IsEditor() || m_SandboxProjectPath.empty() || m_RebuildTask) return;
		const auto now = std::chrono::steady_clock::now();
		if (now - m_LastDefinesPoll < std::chrono::seconds(1)) return;
		m_LastDefinesPoll = now;
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) return;
		const std::string defines = FunkeProject::BuildManagedDefineConstants("FUNKE_EDITOR");
		if (defines == m_ScriptDefines) return;

		// IntelliSense follows too; a profile edited in the Build Profiles panel does not save project.json.
		(void)project->WriteManagedDefinesProps();
		const FunkeProject::EditorScriptTarget target = project->GetEditorScriptTarget();
		FNK_INFO_TAG("ScriptSystem", "C# defines changed: scripts now compile as {}{}.",
			FunkeBuildProfile::PlatformDisplayName(target.Platform),
			target.ProfileName.empty() ? std::string() : " (build profile '" + target.ProfileName + "')");
		RebuildAndReload();
	}

	void ManagedScriptHost::RebuildAndReload(const std::vector<std::string>* changedPaths)
	{
		// Drop rebuilds during shutdown — late watcher events would lock the .dll mid-teardown.
		if (Application::IsShuttingDown()) {
			m_RebuildQueued = false;
			return;
		}
		if (changedPaths) {
			m_ManagedChangedPaths.insert(m_ManagedChangedPaths.end(), changedPaths->begin(), changedPaths->end());
		}
		else {
			m_ManagedSourceRescanRequired = true;
		}
		if (m_RebuildTask) {
			m_RebuildQueued = true;
			return;
		}
		if (m_SandboxProjectPath.empty()) {
			m_RebuildQueued = false;
			if (ProjectManager::GetCurrentProject()) {
				m_ManagedRebuildError.clear();
				return;
			}
			m_ManagedRebuildError = "Cannot rebuild C# scripts: managed project path is not configured.";
			FNK_ERROR_TAG("ScriptSystem", "Cannot rebuild C# scripts: managed project path is not configured.");
			return;
		}

		FNK_INFO_TAG("ScriptSystem", "Rebuilding C# scripts...");
		m_ManagedRebuildError.clear();
		const std::string sandboxProjectPath = m_SandboxProjectPath;
		// Snapshot FunkeProject statics on the main thread so the worker
		// can't race with a project reload that mutates them mid-build (M9).
		const std::string buildConfig = FunkeProject::GetActiveBuildConfiguration();
		if (FunkeProject* project = ProjectManager::GetCurrentProject()) {
			m_ManagedBuildOutputPath = project->GetUserAssemblyOutputPath(buildConfig);
		}
		else {
			m_ManagedBuildOutputPath = m_UserAssemblyPath;
		}
		const char* primarySymbol = Application::IsEditor() ? "FUNKE_EDITOR" : "FUNKE_BUILD";
		const std::string defineConstants = FunkeProject::BuildManagedDefineConstants(primarySymbol);
		m_ScriptDefines = defineConstants;
		m_BuildingScriptDefines = defineConstants;
		const std::string defineConstantsArg = "-p:DefineConstants=" + defineConstants;
		// Codegen stays disabled: the running native layout cannot change during managed hot reload.
		const char* codegenArg = "-p:FunkeCodegenEnabled=false";
		const bool inProcess = ManagedScriptCompiler::EnsureLoaded();
		ManagedScriptCompiler::Request compileRequest{
			sandboxProjectPath, buildConfig, { codegenArg, defineConstantsArg }, m_ManagedBuildOutputPath };
		compileRequest.ChangedPaths = std::move(m_ManagedChangedPaths);
		compileRequest.RescanSources = m_ManagedSourceRescanRequired;
		m_ManagedChangedPaths.clear();
		m_ManagedSourceRescanRequired = false;
		m_RebuildTask = LaunchTask([sandboxProjectPath, buildConfig, defineConstantsArg, codegenArg, inProcess, compileRequest]() {
			if (inProcess) {
				const ManagedScriptCompiler::Result compiled = ManagedScriptCompiler::Compile(compileRequest);
				if (compiled.Status == ManagedScriptCompiler::Status::Compiled) {
					FNK_INFO_TAG("ScriptSystem", "C# scripts compiled {} in {:.0f} ms{}", compiled.FullBuild ? "with MSBuild" : "in-process", compiled.ElapsedMs,
						compiled.Evaluated ? " (project re-evaluated)" : "");
					Process::Result result;
					result.ExitCode = 0;
					result.Output = compiled.Diagnostics;
					return result;
				}
				if (compiled.Status == ManagedScriptCompiler::Status::Failed) {
					Process::Result result;
					result.ExitCode = 1;
					result.Output = compiled.Diagnostics;
					return result;
				}
				FNK_INFO_TAG("ScriptSystem", "Running dotnet build: {}", compiled.Message);
			}
			return Process::Run({
				"dotnet",
				"build",
				sandboxProjectPath,
				"-c", buildConfig,
				"--nologo",
				"-v", "q",
				"-nodeReuse:false",
				"-p:UseSharedCompilation=false",
				codegenArg,
				defineConstantsArg
			}, {}, std::chrono::minutes(5));
		});
	}

	void ManagedScriptHost::TeardownManagedScripts(Scene& scene)
	{
		if (!ScriptEngine::IsInitialized()) {
			return;
		}

		TeardownGuard guard;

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

	ScriptLanguageHost& GetManagedScriptLanguageHost() {
		static ManagedScriptHost host;
		return host;
	}
} // namespace Funke
