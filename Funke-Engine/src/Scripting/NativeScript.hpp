#pragma once

#include "Core/Export.hpp"
#include "Core/Base.hpp"
#include "Components/ComponentUtils.hpp"
#if FUNKE_WITH_2D
#include "Components/General/Transform2DComponent.hpp"
#endif
#include "Scene/Scene.hpp"
#include "Scripting/NativeEngineAPI.hpp"
#include "Scripting/NativeCoroutine.hpp"
#include "Scripting/NativeReloadState.hpp"
#include "Scripting/NativeScriptRegistry.hpp"
#include "Scripting/ScriptInstance.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Scripting/NativeScriptField.hpp"
#include <Utils/StringHelper.hpp>

#include <cstdint>
#include <string>
#include <source_location>
#include <type_traits>
#include <utility>

namespace Funke {

	// The returned object belongs to the project and expires on unload or script reload.
	FUNKE_API NativeScript* LoadNativeDataAsset(uint64_t guid);

	struct NativePrintValue {
		std::string Text;
		std::source_location Location;
		template <typename T>
		NativePrintValue(T&& value, std::source_location location = std::source_location::current())
			: Text(StringHelper::ToString(std::forward<T>(value))), Location(location) {}
	};

	class NativeScript {
	public:
		virtual ~NativeScript() = default;

		virtual void OnAwake() {}
		virtual void OnEnable() {}
		virtual void OnDisable() {}
		virtual void OnApplicationStart() {}
		virtual void OnApplicationPaused() {}
		virtual void OnApplicationQuit() {}
		virtual void OnApplicationFocus(bool) {}
		virtual void OnCollisionEnter2D(const ScriptHostContact&) {}
		virtual void OnCollisionStay2D(const ScriptHostContact&) {}
		virtual void OnCollisionExit2D(const ScriptHostContact&) {}
		virtual void OnTriggerEnter2D(const ScriptHostContact&) {}
		virtual void OnTriggerStay2D(const ScriptHostContact&) {}
		virtual void OnTriggerExit2D(const ScriptHostContact&) {}
		virtual void OnCollisionEnter3D(const ScriptHostContact&) {}
		virtual void OnCollisionStay3D(const ScriptHostContact&) {}
		virtual void OnCollisionExit3D(const ScriptHostContact&) {}
		virtual void OnTriggerEnter3D(const ScriptHostContact&) {}
		virtual void OnTriggerStay3D(const ScriptHostContact&) {}
		virtual void OnTriggerExit3D(const ScriptHostContact&) {}
		virtual void Start() {}
		virtual void Update() {}
		virtual void FixedUpdate() {}
		virtual void OnDestroy() {}
		virtual const NativeScriptField* GetFields(uint32_t* count) const noexcept {
			return NativeScriptRegistry::FieldsOf(typeid(*this), count);
		}

		// Optional hand-over across a rebuild while playing. Capture runs on the old instance before OnDestroy; Restore runs
		// on its replacement after OnAwake, OnEnable and Start. Raise the version when stored values change their meaning:
		// a state of another version is dropped with a warning.
		virtual uint32_t GetReloadStateVersion() const { return 1; }
		virtual void CaptureReloadState(NativeReloadState&) const {}
		virtual void RestoreReloadState(NativeReloadState&) {}

		uint64_t RunCoroutine(Coroutine routine) { return NativeCoroutines::Run(this, std::move(routine)); }
		void StopCoroutine(uint64_t id) { if (id) NativeCoroutines::Cancel(this, id); }
		void StopAllCoroutines() { NativeCoroutines::Cancel(this, 0); }

		void Print(std::source_location location = std::source_location::current()) const {
			if (g_EngineAPI && g_EngineAPI->LogInfo) g_EngineAPI->LogInfo("", location.file_name(), static_cast<int>(location.line()));
		}

		template <typename... Args>
		void Print(NativePrintValue first, Args&&... args) const {
			if (g_EngineAPI && g_EngineAPI->LogInfo) g_EngineAPI->LogInfo(StringHelper::ToString(first.Text, std::forward<Args>(args)...).c_str(), first.Location.file_name(), static_cast<int>(first.Location.line()));
		}

		EntityHandle GetEntityHandle() const { return m_Entity; }
		Entity GetEntity() const {
			if (!m_Scene) FNK_THROW(FunkeErrorCode::InvalidHandle, "Cannot get entity from unbound script");
			return m_Scene->GetEntity(m_Entity);
		}
		Scene* GetScene() const { return m_Scene; }
		entt::registry* GetRegistry() const { return m_Scene ? &m_Scene->GetRegistry() : nullptr; }

		template<typename TComponent>
		ComponentRef<TComponent> GetComponentRef() {
			const entt::registry* registry = GetRegistry();
			if (!registry || m_Entity == entt::null || !registry->valid(m_Entity)) return {};
			return m_Scene->GetEntity(m_Entity).GetComponentRef<TComponent>();
		}

		template<typename TComponent>
		ComponentRef<const TComponent> GetComponentRef() const {
			const entt::registry* registry = GetRegistry();
			if (!registry || m_Entity == entt::null || !registry->valid(m_Entity)) return {};
			const Entity entity = m_Scene->GetEntity(m_Entity);
			return entity.GetComponentRef<TComponent>();
		}

		template<typename TComponent, typename... Args>
			requires (!std::is_empty_v<TComponent> && !std::is_base_of_v<NativeScript, TComponent>)
		TComponent& AddComponent(Args&&... args) {
			entt::registry& registry = RequireValidRegistry("Cannot add component to invalid entity");
			return ComponentUtils::AddComponent<TComponent>(registry, m_Entity, std::forward<Args>(args)...);
		}

		template<typename TTag>
			requires (std::is_empty_v<TTag> && !std::is_base_of_v<NativeScript, TTag>)
		FNK_FORCE_INLINE void AddComponent() {
			entt::registry& registry = RequireValidRegistry("Cannot add tag component to invalid entity");
			ComponentUtils::AddComponent<TTag>(registry, m_Entity);
		}

		template<typename TComponent, typename... Args>
			requires (!std::is_empty_v<TComponent> && !std::is_base_of_v<NativeScript, TComponent>)
		TComponent& GetOrAddComponent(Args&&... args) {
			if (auto* component = TryGetComponent<TComponent>()) return *component;
			return AddComponent<TComponent>(std::forward<Args>(args)...);
		}

		template<typename TTag>
			requires (std::is_empty_v<TTag> && !std::is_base_of_v<NativeScript, TTag>)
		FNK_FORCE_INLINE void GetOrAddComponent() {
			if (!HasComponent<TTag>()) AddComponent<TTag>();
		}

		template<typename TComponent>
			requires (!std::is_base_of_v<NativeScript, TComponent>)
		FNK_FORCE_INLINE bool HasComponent() const {
			entt::registry* registry = GetRegistry();
			return registry && m_Entity != entt::null && registry->valid(m_Entity)
				&& ComponentUtils::HasComponent<TComponent>(*registry, m_Entity);
		}

		template<typename TComponent>
			requires (!std::is_base_of_v<NativeScript, TComponent>)
		TComponent& GetComponent() {
			entt::registry& registry = RequireValidRegistry("Cannot get component from invalid entity");
			return ComponentUtils::GetComponent<TComponent>(registry, m_Entity);
		}

		template<typename TComponent>
			requires (!std::is_base_of_v<NativeScript, TComponent>)
		const TComponent& GetComponent() const {
			const entt::registry& registry = RequireValidRegistry("Cannot get component from invalid entity");
			return ComponentUtils::GetComponent<TComponent>(registry, m_Entity);
		}

		template<typename TComponent>
			requires (!std::is_empty_v<TComponent> && !std::is_base_of_v<NativeScript, TComponent>)
		TComponent* TryGetComponent() {
			entt::registry* registry = GetRegistry();
			if (!registry || m_Entity == entt::null) return nullptr;
			return ComponentUtils::TryGetComponent<TComponent>(*registry, m_Entity);
		}

		template<typename TComponent>
			requires (!std::is_empty_v<TComponent> && !std::is_base_of_v<NativeScript, TComponent>)
		const TComponent* TryGetComponent() const {
			const entt::registry* registry = GetRegistry();
			if (!registry || m_Entity == entt::null) return nullptr;
			return ComponentUtils::TryGetComponent<TComponent>(*registry, m_Entity);
		}

		template<typename TComponent>
			requires (!std::is_empty_v<TComponent>)
		bool TryGetComponent(TComponent*& out) {
			out = TryGetComponent<TComponent>();
			return out != nullptr;
		}

		template<typename TComponent>
			requires (!std::is_empty_v<TComponent>)
		bool TryGetComponent(const TComponent*& out) const {
			out = TryGetComponent<TComponent>();
			return out != nullptr;
		}

		template<typename TComponent>
			requires (!std::is_base_of_v<NativeScript, TComponent>)
		void RemoveComponent() {
			entt::registry* registry = GetRegistry();
			if (!registry || m_Entity == entt::null || !registry->valid(m_Entity)) {
				return;
			}
			ComponentUtils::RemoveComponent<TComponent>(*registry, m_Entity);
		}

		template<typename TScript>
			requires std::is_base_of_v<NativeScript, TScript>
		FNK_FORCE_INLINE TScript* AddComponent() {
			return EntityScriptOps::AddScriptToEntity<TScript>(m_Scene, m_Entity);
		}

		template<typename TScript>
			requires std::is_base_of_v<NativeScript, TScript>
		FNK_FORCE_INLINE TScript* GetOrAddComponent() {
			if (auto* script = GetComponent<TScript>()) return script;
			return AddComponent<TScript>();
		}

		template<typename TScript>
			requires std::is_base_of_v<NativeScript, TScript>
		bool HasComponent() const {
			return EntityScriptOps::HasScriptOnEntity<TScript>(m_Scene, m_Entity);
		}

		template<typename TScript>
			requires std::is_base_of_v<NativeScript, TScript>
		FNK_FORCE_INLINE TScript* GetComponent() {
			return EntityScriptOps::GetScriptOnEntity<TScript>(m_Scene, m_Entity);
		}

		template<typename TScript>
			requires std::is_base_of_v<NativeScript, TScript>
		FNK_FORCE_INLINE const TScript* GetComponent() const {
			return EntityScriptOps::GetScriptOnEntity<TScript>(m_Scene, m_Entity);
		}

		template<typename TScript>
			requires std::is_base_of_v<NativeScript, TScript>
		FNK_FORCE_INLINE TScript* TryGetComponent() { return GetComponent<TScript>(); }

		template<typename TScript>
			requires std::is_base_of_v<NativeScript, TScript>
		FNK_FORCE_INLINE const TScript* TryGetComponent() const { return GetComponent<TScript>(); }

		template<typename TScript>
			requires std::is_base_of_v<NativeScript, TScript>
		void RemoveComponent() {
			(void)EntityScriptOps::RemoveScriptFromEntity<TScript>(m_Scene, m_Entity);
		}

	private:
		entt::registry& RequireValidRegistry(const char* message) {
			entt::registry* registry = GetRegistry();
			if (!registry || m_Entity == entt::null || !registry->valid(m_Entity)) {
				FNK_THROW(FunkeErrorCode::InvalidHandle, message);
			}
			return *registry;
		}

		const entt::registry& RequireValidRegistry(const char* message) const {
			entt::registry* registry = GetRegistry();
			if (!registry || m_Entity == entt::null || !registry->valid(m_Entity)) {
				FNK_THROW(FunkeErrorCode::InvalidHandle, message);
			}
			return *registry;
		}

		friend class NativeScriptHost;
		friend struct NativeScriptFactory;
		EntityHandle m_Entity = entt::null;
		// ScriptCallback bits; a class registered by hand keeps "wants everything".
		uint32_t m_CallbackMask = ScriptInstance::k_CallbackMaskUnknown;
		Scene* m_Scene = nullptr;

	public:
		uint32_t GetCallbackMask() const { return m_CallbackMask; }
	};

	// Creates registered classes and notes which per-frame callbacks they override, so the scheduler can leave
	// out scripts that have nothing to do in a frame or physics step.
	struct NativeScriptFactory {
		template <typename T>
		static constexpr uint32_t CallbackMask() {
			// An override that cannot be named here (private, overloaded) counts as present.
			uint32_t mask = ScriptInstance::k_CallbackMaskUnknown >> 1;
			using Inherited = void (NativeScript::*)();
			if constexpr (requires { &T::Update; }) {
				if constexpr (std::is_same_v<decltype(&T::Update), Inherited>) mask &= ~uint32_t(ScriptCallback_Update);
			}
			if constexpr (requires { &T::FixedUpdate; }) {
				if constexpr (std::is_same_v<decltype(&T::FixedUpdate), Inherited>) mask &= ~uint32_t(ScriptCallback_FixedUpdate);
			}
			return mask;
		}

		template <typename T>
		static NativeScript* Create() {
			NativeScript* script = new T();
			script->m_CallbackMask = CallbackMask<T>();
			return script;
		}
	};

} // namespace Funke

#define FNK_NATIVE_LOG_INFO(msg)  do { if (Funke::g_EngineAPI && Funke::g_EngineAPI->LogInfo) Funke::g_EngineAPI->LogInfo(msg, __FILE__, __LINE__); } while(0)
#define FNK_NATIVE_LOG_WARN(msg)  do { if (Funke::g_EngineAPI && Funke::g_EngineAPI->LogWarn) Funke::g_EngineAPI->LogWarn(msg, __FILE__, __LINE__); } while(0)
#define FNK_NATIVE_LOG_ERROR(msg) do { if (Funke::g_EngineAPI && Funke::g_EngineAPI->LogError) Funke::g_EngineAPI->LogError(msg, __FILE__, __LINE__); } while(0)

#define FNK_NATIVE_JOIN_IMPL(a, b) a##b
#define FNK_NATIVE_JOIN(a, b) FNK_NATIVE_JOIN_IMPL(a, b)
#define FNK_REGISTER_SCRIPT_IMPL(ClassName, Id, Prefix) \
	namespace { struct FNK_NATIVE_JOIN(NativeAutoReg_, Id) { \
		FNK_NATIVE_JOIN(NativeAutoReg_, Id)() { \
			Funke::NativeScriptRegistry::Register(Prefix #ClassName, &Funke::NativeScriptFactory::Create<ClassName>); \
			Funke::NativeScriptRegistry::RegisterType(typeid(ClassName), Prefix #ClassName, &Funke::NativeFields::Automatic<ClassName>); \
		} \
	} FNK_NATIVE_JOIN(s_NativeAutoReg_, Id); }
#define REGISTER_SCRIPT(ClassName) FNK_REGISTER_SCRIPT_IMPL(ClassName, __COUNTER__, "")
#define REGISTER_SCENE_SYSTEM(ClassName) FNK_REGISTER_SCRIPT_IMPL(ClassName, __COUNTER__, "cpp:scene:")
#define REGISTER_GLOBAL_SYSTEM(ClassName) FNK_REGISTER_SCRIPT_IMPL(ClassName, __COUNTER__, "cpp:global:")
#define REGISTER_DATA_ASSET(ClassName) FNK_REGISTER_SCRIPT_IMPL(ClassName, __COUNTER__, "cpp:data:")
