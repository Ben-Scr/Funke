#pragma once
#include "Core/Export.hpp"
#include "Inspector/PropertyType.hpp"
#include "Scene/EntityHandle.hpp"
#include <filesystem>
#include <memory>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include <cstdint>

namespace Funke {

	class NativeScript;
	class Coroutine;
	struct NativeEngineAPI;
	class Scene;

	struct NativeScriptFieldInfo {
		std::string Name;
		std::string DisplayName;
		std::string Tooltip;
		std::string DefaultValue;
		PropertyType Type = PropertyType::None;
		PropertyType ItemType = PropertyType::None;
		std::vector<std::pair<std::string, PropertyType>> ItemFields;
		std::string Header, EnabledIfField, EnabledIfValue, ComponentType;
		int HeaderSize = 0;
		float Space = 0;
		bool ReadOnly = false;
		bool HasClamp = false;
		double ClampMin = 0.0;
		double ClampMax = 0.0;
		std::shared_ptr<EnumDescriptor> Enum;
	};

	class FUNKE_API NativeScriptHost {
	public:
		using CreateFn  = NativeScript* (*)(const char*);
		using DestroyFn = void (*)(NativeScript*);
		using HasFn     = int (*)(const char*);
		using NameFn    = const char* (*)(uint32_t);

		static const NativeEngineAPI& GetEngineAPI();
		// REGISTER_SCRIPT classes linked into the engine module.
		void LoadLinkedScripts();
		// Same with another module's registry: NativeScriptRegistry lives in a header, so a test binary or a
		// statically linked game module has its own copy and passes its factories here.
		void LoadLinkedScripts(CreateFn create, DestroyFn destroy, HasFn has, NameFn name);
		std::vector<std::string> RegisteredClasses(std::string_view prefix) const;
		std::string FieldJson(const std::string& className, const NativeScript* instance = nullptr);
		bool LoadDLL(const std::string& dllPath);
		void UnloadDLL();
		bool IsLoaded() const { return m_CreateFn != nullptr; }
		bool Reload();

		NativeScript* CreateInstance(const std::string& className, EntityHandle entity, Scene* scene);
		void DestroyInstance(NativeScript* script);
		void DestroyAllInstances();
		uint64_t RunCoroutine(NativeScript* owner, Coroutine routine);
		void CancelCoroutines(NativeScript* owner, uint64_t id = 0);
		void PumpCoroutines(bool fixed, float deltaTime);

		bool HasClass(const std::string& className);
		std::vector<NativeScriptFieldInfo> GetFieldDefinitions(const std::string& className);
		bool GetFieldValue(const NativeScript* script, const std::string& name, std::string& out) const;
		bool SetFieldValue(NativeScript* script, const std::string& name, const std::string& value) const;
		std::unordered_map<std::string, std::string> GetFieldValues(const NativeScript* script) const;
		const std::string& GetDLLPath() const { return m_DllPath; }
		// Changes with every load and unload, so a caller can tell that the classes and fields it validated may be gone.
		uint64_t GetLoadGeneration() const { return m_LoadGeneration; }
		// False for a pointer this host never created or already destroyed (e.g. by an unload); never dereference it then.
		bool IsLiveInstance(const NativeScript* script) const;

	private:
		NameFn m_NameFn = nullptr;
		using InitFn    = void (*)(void* engineAPI);

		void* m_DllHandle = nullptr;
		CreateFn  m_CreateFn = nullptr;
		DestroyFn m_DestroyFn = nullptr;
		HasFn     m_HasFn = nullptr;
		std::string m_DllPath;
		std::filesystem::path m_LoadedDllPath;

		std::vector<NativeScript*> m_LiveInstances;
		std::unordered_map<std::string, std::vector<NativeScriptFieldInfo>> m_FieldDefinitions;
		struct Routine;
		std::map<uint64_t, std::shared_ptr<Routine>> m_Routines;
		uint64_t m_LastRoutine = 0;
		void StepRoutine(uint64_t id, bool initial, bool fixed, float deltaTime);
		uint32_t m_CallbackDepth = 0;
		uint64_t m_LoadGeneration = 0;
		bool m_DestroyingAll = false;
	};

} // namespace Funke
