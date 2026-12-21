#include "pch.hpp"
#include "Scene/Scene.hpp"
#include "Scene/ComponentAccess.hpp"
#include "Diagnostics/LoadingDiagnostics.hpp"
#include "Scene/SceneExtensions.hpp"
#if FUNKE_WITH_2D
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Graphics/ParticleSystem2DComponent.hpp"
#endif
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/SceneExecutionContext.hpp"
#include "Scripting/ScriptEngine.hpp"

#include <algorithm>
#include <exception>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke {
	namespace {
		class ManagedSceneSystem final : public SceneSystem {
		public:
			explicit ManagedSceneSystem(std::string className)
				: m_ClassName(std::move(className)) {}

			~ManagedSceneSystem() noexcept override
			{
				const uint32_t handle = std::exchange(m_Handle, 0);
				if (handle == 0) return;

				// A failed Awake owns an instance but must not receive lifecycle callbacks.
				try {
					ScriptEngine::DestroySceneSystemInstance(handle);
				}
				catch (...) {
				}
			}

			const std::string& GetClassName() const { return m_ClassName; }
			uint32_t GetHandle() const { return m_Handle; }
			bool HasEnteredLifecycle() const { return m_Handle != 0 || m_AwakeInvoked || m_StartInvoked; }

			void Start(Scene& scene) override
			{
				if (!EnsureInstance(scene, true)) return;
				if (!IsEnabled()) return;
				InvokeEnableIfNeeded();
				if (!IsEnabled()) return;
				InvokeStartIfNeeded();
			}

			void Update(Scene&) override
			{
				if (!ShouldRunInCurrentMode()) {
					return;
				}
				if (m_Handle != 0) {
					FUNKE_PROFILE_SCOPE("ManagedSceneSystem");
					ScriptEngine::InvokeSceneSystemUpdate(m_Handle);
				}
			}

			// Lazy-creates managed instance and guards against double-fire across reload.
			void Awake(Scene& scene) override
			{
				if (!EnsureInstance(scene, false)) return;
				InvokeAwakeIfNeeded();
			}

			void FixedUpdate(Scene&) override
			{
				if (!ShouldRunInCurrentMode()) {
					return;
				}
				if (m_Handle != 0) {
					ScriptEngine::InvokeSceneSystemFixedUpdate(m_Handle);
				}
			}

			void OnEnable(Scene& scene) override
			{
				// If a SceneSystem starts disabled, Awake/Start are skipped by the
				// scene lifecycle. Enabling it later from code should still bring
				// the managed instance fully online before the next Update.
				if (!EnsureInstance(scene, true)) return;
				InvokeAwakeIfNeeded();
				if (!IsEnabled()) return;
				InvokeEnableIfNeeded();
				if (!IsEnabled()) return;
				InvokeStartIfNeeded();
			}

			void OnDisable(Scene&) override
			{
				if (m_Handle != 0 && m_EnableInvoked) {
					m_EnableInvoked = false;
					ScriptEngine::InvokeSceneSystemDisable(m_Handle);
				}
			}

			void OnDestroy(Scene&) override
			{
				const uint32_t handle = std::exchange(m_Handle, 0);
				const bool wasEnabled = std::exchange(m_EnableInvoked, false);
				m_StartInvoked = false;
				m_AwakeInvoked = false;
				if (handle == 0) return;
				if (wasEnabled) ScriptEngine::InvokeSceneSystemDisable(handle);
				ScriptEngine::InvokeSceneSystemDestroy(handle);
				ScriptEngine::DestroySceneSystemInstance(handle);
			}

		private:
			bool ShouldRunInCurrentMode() const
			{
				return !Application::IsEditor() || Application::GetIsPlaying();
			}

			bool EnsureInstance(Scene& scene, bool warnIfMissing)
			{
				if (!ShouldRunInCurrentMode()) {
					return false;
				}

				if (m_Handle != 0) {
					return true;
				}

				// A host with scripting off can edit registrations without compiling or running systems.
				// Some minimal hosts explicitly load a script assembly after startup.
				if (const auto* app = Application::GetInstance(); app && !ScriptEngine::IsInitialized() && !app->GetConfiguration().EnableScripting)
					return false;

				if (!ScriptEngine::SceneSystemClassExists(m_ClassName)) {
					if (warnIfMissing) {
						FNK_CORE_WARN_TAG("Scene", "SceneSystem '{}' was registered on scene '{}' but no matching class was found", m_ClassName, scene.GetName());
					}
					return false;
				}

				m_Handle = ScriptEngine::CreateSceneSystemInstance(m_ClassName, scene.GetName(), &scene);
				ApplyFieldOverrides(scene);
				return m_Handle != 0;
			}

			void InvokeAwakeIfNeeded()
			{
				if (m_Handle != 0 && !m_AwakeInvoked) {
					m_AwakeInvoked = true;
					ScriptEngine::InvokeSceneSystemAwake(m_Handle);
				}
			}

			void InvokeEnableIfNeeded()
			{
				if (m_Handle != 0 && !m_EnableInvoked) {
					m_EnableInvoked = true;
					ScriptEngine::InvokeSceneSystemEnable(m_Handle);
				}
			}

			void InvokeStartIfNeeded()
			{
				if (m_Handle != 0 && !m_StartInvoked) {
					m_StartInvoked = true;
					ScriptEngine::InvokeSceneSystemStart(m_Handle);
				}
			}

			void ApplyFieldOverrides(Scene& scene)
			{
				if (m_Handle == 0) return;
				const auto* overrides = scene.GetSceneSystemFieldValues(m_ClassName);
				if (!overrides) return;

				// Entity-ref fields (e.g. a Transform2D pointing at the Player) resolve
				// against ScriptEngine::GetScene(). In the standalone runtime these scene-
				// system overrides are applied during the scene's Awake pass, BEFORE the
				// scene is registered as loaded/active, so without a current-scene scope
				// ResolveEntityReference has nothing to search and the ref silently
				// resolves to null (the editor dodges this by applying scene-system fields
				// at play-start, after the scene is live). Point the current scene at this
				// one for the duration of the apply, mirroring ScriptSystem's ScriptSceneScope.
				Scene* const previousScene = ScriptEngine::GetScene();
				ScriptEngine::SetScene(&scene);
				for (const auto& [fieldName, value] : *overrides) {
					ScriptEngine::SetSceneSystemField(m_Handle, fieldName.c_str(), value.c_str());
				}
				ScriptEngine::SetScene(previousScene);
			}

			std::string m_ClassName;
			uint32_t m_Handle = 0;
			bool m_EnableInvoked = false;
			bool m_AwakeInvoked = false; // H7
			bool m_StartInvoked = false;
		};

		bool IsManagedSceneSystem(const std::unique_ptr<SceneSystem>& system)
		{
			return dynamic_cast<ManagedSceneSystem*>(system.get()) != nullptr;
		}
	}

	bool Scene::HasSceneSystem(const std::string& className) const
	{
		return std::find(m_SceneSystemClassNames.begin(), m_SceneSystemClassNames.end(), className) != m_SceneSystemClassNames.end();
	}

	bool Scene::AddSceneSystem(const std::string& className)
	{
		if (className.empty() || HasSceneSystem(className)) {
			return false;
		}

		auto managedSystem = std::make_unique<ManagedSceneSystem>(className);
		SceneSystem* system = managedSystem.get();
		m_SceneSystemClassNames.push_back(className);
		m_Systems.push_back(std::move(managedSystem));

		if (m_IsLoaded && !m_LifecycleSuspended
			&& (!Application::IsEditor() || Application::GetIsPlaying())) {
			SceneExecutionScope executionScope(*this);
			system->Awake(*this);
			system->Start(*this);
			if (auto* gameSystem = dynamic_cast<ManagedSceneSystem*>(system);
				gameSystem && gameSystem->HasEnteredLifecycle()
				&& std::find(m_AwakenedSystems.begin(), m_AwakenedSystems.end(), system) == m_AwakenedSystems.end()) {
				m_AwakenedSystems.push_back(system);
			}
		}

		MarkDirty();
		return true;
	}

	bool Scene::RemoveSceneSystem(size_t index)
	{
		if (index >= m_SceneSystemClassNames.size()) {
			return false;
		}

		const std::string className = m_SceneSystemClassNames[index];
		for (auto it = m_Systems.begin(); it != m_Systems.end(); ++it) {
			if (auto* managedSystem = dynamic_cast<ManagedSceneSystem*>(it->get());
				managedSystem && ScriptEngine::ManagedTypeNamesMatch(managedSystem->GetClassName(), className)) {
				if (m_IsLoaded && !m_LifecycleSuspended) {
					SceneExecutionScope executionScope(*this);
					managedSystem->OnDisable(*this);
					managedSystem->OnDestroy(*this);
				}
				m_AwakenedSystems.erase(std::remove(m_AwakenedSystems.begin(), m_AwakenedSystems.end(), managedSystem), m_AwakenedSystems.end());
				m_Systems.erase(it);
				break;
			}
		}

		m_SceneSystemClassNames.erase(m_SceneSystemClassNames.begin() + static_cast<std::ptrdiff_t>(index));
		m_SceneSystemFieldOverrides.erase(className);
		MarkDirty();
		return true;
	}

	bool Scene::MoveSceneSystem(size_t fromIndex, size_t toIndex)
	{
		if (fromIndex >= m_SceneSystemClassNames.size() || toIndex >= m_SceneSystemClassNames.size() || fromIndex == toIndex) {
			return false;
		}

		// Reorder the names list.
		const std::string movedClassName = m_SceneSystemClassNames[fromIndex];
		m_SceneSystemClassNames.erase(m_SceneSystemClassNames.begin() + static_cast<std::ptrdiff_t>(fromIndex));
		m_SceneSystemClassNames.insert(m_SceneSystemClassNames.begin() + static_cast<std::ptrdiff_t>(toIndex), movedClassName);

		// Reorder managed systems to match new name order WITHOUT firing OnDisable/OnDestroy — drag-reorder must not trigger lifecycle callbacks.
		std::vector<std::unique_ptr<SceneSystem>> managedExtracted;
		std::vector<size_t> managedSlots;
		managedExtracted.reserve(m_SceneSystemClassNames.size());
		managedSlots.reserve(m_SceneSystemClassNames.size());

		for (size_t i = 0; i < m_Systems.size(); ++i) {
			if (IsManagedSceneSystem(m_Systems[i])) {
				managedExtracted.push_back(std::move(m_Systems[i]));
				managedSlots.push_back(i);
			}
		}

		std::vector<std::unique_ptr<SceneSystem>> managedReordered;
		managedReordered.reserve(m_SceneSystemClassNames.size());
		for (const std::string& className : m_SceneSystemClassNames) {
			bool placed = false;
			for (auto it = managedExtracted.begin(); it != managedExtracted.end(); ++it) {
				if (!*it) continue;
				auto* mg = static_cast<ManagedSceneSystem*>(it->get());
				if (mg->GetClassName() == className) {
					managedReordered.push_back(std::move(*it));
					placed = true;
					break;
				}
			}
			if (!placed) {
				managedReordered.push_back(std::make_unique<ManagedSceneSystem>(className));
			}
		}

		for (size_t i = 0; i < managedSlots.size() && i < managedReordered.size(); ++i) {
			m_Systems[managedSlots[i]] = std::move(managedReordered[i]);
		}
		for (size_t i = managedSlots.size(); i < managedReordered.size(); ++i) {
			m_Systems.push_back(std::move(managedReordered[i]));
		}

		// Purge m_AwakenedSystems raw pointers that match leftover managedExtracted entries before they dangle.
		std::erase_if(m_AwakenedSystems, [&](SceneSystem* awakened) {
			for (const auto& leftover : managedExtracted) {
				if (leftover && leftover.get() == awakened) {
					return true;
				}
			}
			return false;
		});

		MarkDirty();
		return true;
	}

	void Scene::ClearSceneSystems()
	{
		for (auto it = m_Systems.begin(); it != m_Systems.end(); ) {
			if (IsManagedSceneSystem(*it)) {
				SceneSystem* system = it->get();
				if (m_IsLoaded && !m_LifecycleSuspended) {
					SceneExecutionScope executionScope(*this);
					system->OnDisable(*this);
					system->OnDestroy(*this);
				}
				m_AwakenedSystems.erase(std::remove(m_AwakenedSystems.begin(), m_AwakenedSystems.end(), system), m_AwakenedSystems.end());
				it = m_Systems.erase(it);
			}
			else {
				++it;
			}
		}
		m_SceneSystemClassNames.clear();
		m_SceneSystemFieldOverrides.clear();
	}

	uint32_t Scene::GetSceneSystemHandle(const std::string& className) const
	{
		for (const auto& sysPtr : m_Systems) {
			const auto* managedSystem = dynamic_cast<const ManagedSceneSystem*>(sysPtr.get());
			if (managedSystem && ScriptEngine::ManagedTypeNamesMatch(managedSystem->GetClassName(), className)) {
				return managedSystem->GetHandle();
			}
		}
		return 0;
	}

	void Scene::SetSceneSystemFieldValue(const std::string& className, const std::string& fieldName, const std::string& value)
	{
		m_SceneSystemFieldOverrides[className][fieldName] = value;
	}

	const std::unordered_map<std::string, std::string>* Scene::GetSceneSystemFieldValues(const std::string& className) const
	{
		auto it = m_SceneSystemFieldOverrides.find(className);
		if (it == m_SceneSystemFieldOverrides.end()) return nullptr;
		return &it->second;
	}

	void Scene::ClearSceneSystemFieldOverrides(const std::string& className)
	{
		m_SceneSystemFieldOverrides.erase(className);
	}

	bool Scene::IsSceneSystemEnabled(const std::string& className) const
	{
		if (className.empty()) {
			return false;
		}

		for (const auto& system : m_Systems) {
			const auto* managedSystem = dynamic_cast<const ManagedSceneSystem*>(system.get());
			if (managedSystem && ScriptEngine::ManagedTypeNamesMatch(managedSystem->GetClassName(), className)) {
				return managedSystem->IsEnabled();
			}
		}

		return false;
	}

	bool Scene::SetSceneSystemEnabled(const std::string& className, bool enabled)
	{
		if (className.empty()) {
			return false;
		}

		for (auto& system : m_Systems) {
			auto* managedSystem = dynamic_cast<ManagedSceneSystem*>(system.get());
			if (!managedSystem || !ScriptEngine::ManagedTypeNamesMatch(managedSystem->GetClassName(), className)) {
				continue;
			}

			if (managedSystem->IsEnabled() == enabled) {
				return true;
			}

			managedSystem->SetEnabled(enabled, *this);
			SceneSystem* systemBase = managedSystem;
			if (enabled && managedSystem->HasEnteredLifecycle()
				&& std::find(m_AwakenedSystems.begin(), m_AwakenedSystems.end(), systemBase) == m_AwakenedSystems.end()) {
				m_AwakenedSystems.push_back(systemBase);
			}

			MarkDirty();
			return true;
		}

		return false;
	}

	void Scene::ResetManagedSceneSystemsForReload()
	{
		SceneExecutionScope executionScope(*this);
		for (const auto& system : m_Systems) {
			if (system && IsManagedSceneSystem(system)) system->OnDestroy(*this);
		}
	}

	void Scene::StartManagedSceneSystemsForPlayMode()
	{
		if (m_LifecycleSuspended) return;
		SceneExecutionScope executionScope(*this);
		for (const auto& systemPointer : m_Systems) {
			if (!systemPointer || !systemPointer->IsEnabled() || !IsManagedSceneSystem(systemPointer)) {
				continue;
			}

			if (!m_IsLoaded || m_LifecycleSuspended) break;
			SceneSystem* system = systemPointer.get();
			system->Awake(*this);
			if (!m_IsLoaded || m_LifecycleSuspended) break;
			system->Start(*this);
			if (std::find(m_AwakenedSystems.begin(), m_AwakenedSystems.end(), system) == m_AwakenedSystems.end()) {
				m_AwakenedSystems.push_back(system);
			}
		}
	}

	void Scene::RunLifecycleSystems(const std::function<void(SceneSystem&)>& func, size_t* enteredSystemCount) {
		for (const auto& systemPointer : m_Systems) {
			SceneSystem& system = *systemPointer;
			if (!system.IsEnabled()) {
				continue;
			}

			if (enteredSystemCount) {
				++(*enteredSystemCount);
			}

			LoadingScope callbackTiming("Scene.LifecycleCallback");
			func(system);
		}
	}

	void Scene::AwakeSystems(size_t* enteredSystemCount) {
		SceneExecutionScope executionScope(*this);
		m_AwakenedSystems.clear();
		m_AwakenedSystems.reserve(m_Systems.size());
		for (const auto& systemPointer : m_Systems) {
			SceneSystem& system = *systemPointer;
			if (!system.IsEnabled()) {
				continue;
			}

			m_AwakenedSystems.push_back(&system);
			if (enteredSystemCount) {
				++(*enteredSystemCount);
			}
			LoadingScope callbackTiming("Scene.AwakeCallback");
			system.Awake(*this);
		}
	}

	void Scene::StartSystems(size_t* enteredSystemCount) {
		SceneExecutionScope executionScope(*this);
		RunLifecycleSystems([this](SceneSystem& s) { s.Start(*this); }, enteredSystemCount);
	}

	void Scene::InitializeRuntimeComponentState() {
#if FUNKE_WITH_2D
		for (EntityHandle entity : m_Registry.view<Camera2DComponent>()) {
			OnCamera2DComponentConstruct(m_Registry, entity);
		}
		for (EntityHandle entity : m_Registry.view<ParticleSystem2DComponent>()) {
			OnParticleSystem2DComponentConstruct(m_Registry, entity);
		}
#endif
		SceneExtensions::NotifyRuntimeStateInitialized(*this);
	}

	void Scene::UpdateSystems() {
		SceneExecutionScope executionScope(*this);
		// Drain delayed destroys BEFORE system updates so elapsed entities are gone when views are iterated.
		m_PendingDestroys.Advance(Time::GetDeltaTime());
		EntityHandle due;
		while (m_PendingDestroys.PopDue(due)) DestroyEntityInternal(due, true);

		ForeachEnabledSystem("Update", [this](SceneSystem& s) { s.Update(*this); });
	}

	void Scene::FixedUpdateSystems() {
		ForeachEnabledSystem("FixedUpdate", [this](SceneSystem& s) { s.FixedUpdate(*this); });
	}

	void Scene::OnPreRenderSystems() {
		ForeachEnabledSystem("OnPreRender", [this](SceneSystem& s) { s.OnPreRender(*this); });
	}

	void Scene::ForeachEnabledSystem(std::string_view phase, const std::function<void(SceneSystem&)>& func) {
		SceneExecutionScope executionScope(*this);
		for (size_t i = 0; i < m_Systems.size(); ++i) {
			if (!m_IsLoaded || m_LifecycleSuspended) break;
			SceneSystem& system = *m_Systems[i];
			if (!system.IsEnabled()) {
				continue;
			}

			try {
				func(system);
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("Scene", "{} failed in '{}': {}", typeid(system).name(), phase, e.what());
				throw;
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("Scene", "{} failed in '{}' with an unknown exception", typeid(system).name(), phase);
				throw;
			}
		}
	}

	void Scene::DestroyScene() {
		DestroyScene(std::numeric_limits<size_t>::max());
	}

	void Scene::DestroyScene(size_t awakenedSystemCount) {
		ComponentAccess::BeforeMutation(m_Registry);
		SceneExecutionScope executionScope(*this);
		std::vector<SceneSystem*> systemsToDestroy;
		systemsToDestroy.reserve(m_Systems.size());
		const bool fullTeardown = awakenedSystemCount == std::numeric_limits<size_t>::max();

		std::unordered_set<SceneSystem*> alreadyQueued;
		alreadyQueued.reserve(m_AwakenedSystems.size());

		if (!m_AwakenedSystems.empty()) {
			const size_t count = fullTeardown
				? m_AwakenedSystems.size()
				: std::min(awakenedSystemCount, m_AwakenedSystems.size());
			for (size_t i = 0; i < count; ++i) {
				SceneSystem* sys = m_AwakenedSystems[i];
				systemsToDestroy.push_back(sys);
				alreadyQueued.insert(sys);
			}
		}

		if (fullTeardown) {
			// Normal unload also destroys systems added after Awake.
			for (const auto& systemPointer : m_Systems) {
				SceneSystem* system = systemPointer.get();
				if (alreadyQueued.contains(system)) {
					continue;
				}
				const auto* managedSystem = dynamic_cast<const ManagedSceneSystem*>(system);
				if (!system->IsEnabled() && (!managedSystem || managedSystem->GetHandle() == 0)) {
					continue;
				}

				systemsToDestroy.push_back(system);
			}
		}

		std::exception_ptr firstFailure;
		for (auto it = systemsToDestroy.rbegin(); it != systemsToDestroy.rend(); ++it) {
			try {
				LoadingScope callbackTiming("Scene.DestroyCallback");
				(*it)->OnDestroy(*this);
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("Scene", "System error during destroy: {}", e.what());
				if (!firstFailure) {
					firstFailure = std::current_exception();
				}
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("Scene", "Unknown system error during destroy");
				if (!firstFailure) {
					firstFailure = std::current_exception();
				}
			}
		}

		m_AwakenedSystems.clear();

		if (firstFailure) {
			std::rethrow_exception(firstFailure);
		}
	}
} // namespace Funke
