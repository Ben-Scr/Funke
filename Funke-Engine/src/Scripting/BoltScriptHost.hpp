#pragma once

#include "Core/Export.hpp"
#include "Scene/EntityHandle.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace Funke {
	class ScriptInstance;
    struct DevCommandInfo;
    struct DevCommandResult;
	class Entity;
	class Scene;

	namespace BoltScriptHost {
		// The adapter ScriptHosts registers; the script core reaches Bolt only through it.
		ScriptLanguageHost& GetLanguageHost();
		void RegisterNativeStructs();
        DevCommandResult ExecuteDevCommand(const std::string& name, const std::vector<std::string>& args);
        void AppendDevCommands(std::vector<DevCommandInfo>& commands);
        void EnsureEditorProject(const std::filesystem::path& root);
		FUNKE_API std::filesystem::path FindCompilerLibrary();
        FUNKE_API std::filesystem::path DesktopLlvmRelativePath();
        FUNKE_API bool ValidateBuildFiles(const std::vector<std::string>& paths, const std::filesystem::path& core,
            const std::filesystem::path& assembly, const std::filesystem::path& aotDirectory,
            const std::filesystem::path& llvmLibrary, std::string& error);
		FUNKE_API std::string ResolveAsset(const std::string& identity);
		FUNKE_API bool ValidateFiles(const std::vector<std::string>& paths, std::string& error, bool standaloneSet = false);
		FUNKE_API bool ValidateFiles(const std::vector<std::string>& paths, std::string& error, bool standaloneSet,
			const std::filesystem::path& aotDirectory);
		// Shared with every language host (Scripting/ScriptLanguageHost.hpp).
		using Event = ScriptHostEvent;
		using EventData = ScriptHostEventData;
		FUNKE_API std::string ComponentIdentity(const std::string& name);
		using ManagedFieldAccess = ScriptManagedFieldAccess;
		void UpdateManagedComponents(const char* schema, ManagedFieldAccess access, const std::filesystem::path& projectRoot);
		FUNKE_API bool ValidateMixedFiles(const std::vector<std::string>& paths, const std::filesystem::path& core,
			const std::filesystem::path& assembly, std::string& error);
		FUNKE_API bool ValidateMixedFiles(const std::vector<std::string>& paths, const std::filesystem::path& core,
			const std::filesystem::path& assembly, std::string& error, const std::filesystem::path& aotDirectory);
        bool HasDataAsset(uint64_t guid);
        bool HasDataAssetClass(const std::string& type);
        bool CreateDataAsset(const std::string& type, uint64_t guid);
        void DestroyDataAsset(uint64_t guid);
        std::string GetDataAssetFields(uint64_t guid);
        void SetDataAssetField(uint64_t guid, const char* key, const char* value);
        std::string AppendDataAssetTypes(const std::string& managed);
        std::string AppendEditorWindowTypes(const std::string& managed);
        int DrawEditorWindow(const std::string& identity);
        void CloseEditorWindow(const std::string& identity);
		bool IsSystemAsset(const std::string& identity, bool global);
		uint32_t CreateSystem(const std::string& identity, Scene* owner, bool global);
		inline bool IsSystemHandle(uint32_t handle) { return ScriptHosts::IsSystemHandle(handle); }
		void InvokeSystem(uint32_t handle, Event event, Scene* source = nullptr, const EventData& data = {});
		void ReleaseSystem(uint32_t handle);
		void BroadcastSystems(Event event);
		void PumpCoroutines(bool fixed, float deltaTime);
		void SetSystemField(uint32_t handle, const char* name, const char* value);
		const char* SystemFields(uint32_t handle);
		FUNKE_API std::string SystemFieldDefinitions(const std::string& identity);
		using Contact = ScriptHostContact;
		struct Field {
			std::string Name, Type, DisplayName, Value, Tooltip;
			bool ReadOnly = false;
			std::string ReferenceType;
			bool Optional = false;
            std::string HeaderContent, EnabledIfField, EnabledIfValue;
            int HeaderSize = 0;
            float SpaceHeight = 0, ClampMin = 0, ClampMax = 0;
            bool HasSpace = false, HasClamp = false, HasEnabledIf = false, EnabledIfAny = false;
		};
		FUNKE_API std::vector<Field> GetFields(Entity entity, const std::string& identity);
		FUNKE_API void ApplyField(Entity entity, const std::string& identity, const std::string& name);
		void BroadcastApplicationEvent(Event event, Scene* source = nullptr, const EventData& data = {});
		void Dispatch(ScriptInstance& instance, EntityHandle entity, Event event, const Contact& contact = {});
		std::string RebuildErrors();
		bool QueueChangedScripts(bool force = false);
        bool ResetRegisteredPlayState();
		bool ReloadQueuedScripts();
		FUNKE_API bool PollChanges(bool force = false);
		void Shutdown();
	}
}
