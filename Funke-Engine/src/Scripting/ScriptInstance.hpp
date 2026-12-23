#pragma once
#include "Core/Export.hpp"
#include "Scene/EntityHandle.hpp"
#include "Scripting/ScriptType.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <variant>

namespace Funke {

	class NativeScript;
	class NativeReloadState;

	// Rebuilds the per-frame script lists (ScriptSystem) before their next use.
	FUNKE_API void BumpScriptListGeneration();

	// Per-frame managed callbacks a script class may leave un-overridden; mirrors ScriptCallbacks in ScriptInstanceManager.cs.
	enum ScriptCallback : uint32_t {
		ScriptCallback_Update          = 1u << 0,
		ScriptCallback_FixedUpdate     = 1u << 1,
		ScriptCallback_CollisionStay2D = 1u << 2,
		ScriptCallback_TriggerStay2D   = 1u << 3,
		ScriptCallback_CollisionStay3D = 1u << 4,
		ScriptCallback_TriggerStay3D   = 1u << 5,
		// Any of OnCollisionEnter2D/Stay2D/Exit2D; only read for the missing-contact-events warning.
		ScriptCallback_Collision2D     = 1u << 6,
	};

	class FUNKE_API ScriptInstance {
	public:
		ScriptInstance() = default;
		explicit ScriptInstance(const std::string& className, ScriptType type = ScriptType::Managed)
			: m_ClassName(className), m_Type(type) {}

		class SharedManagedClassName {
		public:
			SharedManagedClassName() = default;
			explicit SharedManagedClassName(const std::string& name) : m_Name(std::make_shared<const std::string>(name)) {}
			explicit operator bool() const noexcept { return static_cast<bool>(m_Name); }
		private:
			friend class ScriptInstance;
			std::shared_ptr<const std::string> m_Name;
		};

		static ScriptInstance ForSharedManagedClass(const SharedManagedClassName& name) {
			ScriptInstance instance;
			instance.m_ClassName = name.m_Name;
			instance.m_Type = ScriptType::Managed;
			return instance;
		}

		const std::string& GetClassName() const {
			if (const auto* owned = std::get_if<std::string>(&m_ClassName)) return *owned;
			const auto& shared = std::get<std::shared_ptr<const std::string>>(m_ClassName);
			static const std::string empty;
			return shared ? *shared : empty;
		}
		void SetClassName(const std::string& name) {
			if (&name != &GetClassName()) { m_ClassName = name; m_DataComponentEntry = -1; }
		}

		// Cached by ScriptSystem: -1 unknown, 1 = this entry only lists a C# data component (IComponent) for the
		// Inspector and never becomes a script, 0 = a script. Reset whenever the name or the bound state changes.
		int8_t GetDataComponentEntryCache() const { return m_DataComponentEntry; }
		void SetDataComponentEntryCache(int8_t value) { m_DataComponentEntry = value; }

		void Bind(EntityHandle entity) { m_Entity = entity; m_IsBound = true; }
		void Unbind() { m_Entity = entt::null; m_IsBound = false; m_HasStarted = false; m_HasEnabled = false; m_GCHandle = 0; m_BoltState = 0; m_NativePtr = nullptr; m_CallbackMask = k_CallbackMaskUnknown; m_DataComponentEntry = -1; BumpScriptListGeneration(); }
		bool IsBound() const { return m_IsBound; }
		EntityHandle GetEntity() const { return m_Entity; }

		bool HasStarted() const { return m_HasStarted; }
		void MarkStarted() { m_HasStarted = true; BumpScriptListGeneration(); }
		bool HasEnabled() const { return m_HasEnabled; }
		void MarkEnabled() { m_HasEnabled = true; BumpScriptListGeneration(); }
		void MarkDisabled() { m_HasEnabled = false; BumpScriptListGeneration(); }

		// Managed (C#) instance
		uint32_t GetGCHandle() const { return m_GCHandle; }
		void SetGCHandle(uint32_t handle) { m_GCHandle = handle; m_Type = ScriptType::Managed; m_CallbackMask = k_CallbackMaskUnknown; BumpScriptListGeneration(); }

		// ScriptCallback bits: fetched from C# once per managed instance (see ScriptEngine::WantsCallback), set by
		// REGISTER_SCRIPT for native ones. Bolt keeps its dispatch slot here.
		static constexpr uint32_t k_CallbackMaskUnknown = 0xFFFFFFFFu;
		uint32_t GetCallbackMask() const { return m_CallbackMask; }
		void SetCallbackMask(uint32_t mask) { m_CallbackMask = mask; BumpScriptListGeneration(); }
		bool HasManagedInstance() const { return m_GCHandle != 0; }

		// Native (C++) instance
		NativeScript* GetNativePtr() const { return m_NativePtr; }
		void SetNativePtr(NativeScript* ptr) { m_NativePtr = ptr; m_Type = ScriptType::Native; BumpScriptListGeneration(); }
		bool HasNativeInstance() const { return m_NativePtr != nullptr; }

		// A native callback threw and the instance was destroyed. The attachment stays down while the native script
		// build that failed is loaded (its load generation), so Start and its side effects do not repeat every frame.
		// Survives Unbind; a rebuild, a fresh scene load or ClearFault lifts it.
		bool IsFaultedAt(uint64_t nativeLoadGeneration) const { return m_Fault && m_FaultGeneration == nativeLoadGeneration; }
		const std::string& GetFaultMessage() const {
			static const std::string none;
			return m_Fault ? *m_Fault : none;
		}
		void SetFault(std::string message, uint64_t nativeLoadGeneration) {
			m_Fault = std::make_shared<const std::string>(std::move(message));
			m_FaultGeneration = nativeLoadGeneration;
		}
		void ClearFault() { m_Fault.reset(); m_FaultGeneration = 0; }

		// State of the native instance a rebuild replaced; the new instance takes it after its Start. Survives Unbind.
		void SetReloadState(std::shared_ptr<NativeReloadState> state) { m_ReloadState = std::move(state); }
		std::shared_ptr<NativeReloadState> TakeReloadState() { return std::exchange(m_ReloadState, nullptr); }

		uint64_t GetBoltState() const { return m_BoltState; }
		void SetBoltState(uint64_t value) { m_BoltState = value; }

		bool HasAnyInstance() const { return HasManagedInstance() || HasNativeInstance(); }
		ScriptType GetType() const { return m_Type; }
		void SetType(ScriptType type) { m_Type = type; }

	private:
		std::variant<std::string, std::shared_ptr<const std::string>> m_ClassName;
		EntityHandle m_Entity = entt::null;
		bool m_IsBound = false;
		bool m_HasStarted = false;
		bool m_HasEnabled = false;
		int8_t m_DataComponentEntry = -1;
		ScriptType m_Type = ScriptType::Unknown;
		uint32_t m_GCHandle = 0;
		uint32_t m_CallbackMask = k_CallbackMaskUnknown;
		uint64_t m_BoltState = 0;
		NativeScript* m_NativePtr = nullptr;
		std::shared_ptr<const std::string> m_Fault;
		uint64_t m_FaultGeneration = 0;
		std::shared_ptr<NativeReloadState> m_ReloadState;
	};

} // namespace Funke
