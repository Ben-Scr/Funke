#include "pch.hpp"
#include "Scripting/NativeScriptHost.hpp"
#include "Scripting/NativeScript.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/ScriptSystemInternal.hpp"
#include "Scripting/ScriptBuiltInHostsInternal.hpp"
#include "Core/Log.hpp"
#include "Serialization/Json.hpp"
#include "Core/Platform.hpp"
#include "Core/Time.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#if FUNKE_WITH_2D
#include "Scripting/ScriptTransform2D.hpp"
#endif

#include <chrono>
#include <cstring>
#include <exception>
#include <unordered_set>

namespace Funke {

	// Engine API implementations — these run IN the engine process,
	// called through function pointers from the DLL.

	static void API_LogInfo(const char* msg, const char* file, int line) {
		Log::PrintMessageTagAt({file, line, ""}, Log::Type::Client, Log::Level::Info, "NativeScript", msg ? msg : "");
	}
	static void API_LogWarn(const char* msg, const char* file, int line) {
		Log::PrintMessageTagAt({file, line, ""}, Log::Type::Client, Log::Level::Warn, "NativeScript", msg ? msg : "");
	}
	static void API_LogError(const char* msg, const char* file, int line) {
		Log::PrintMessageTagAt({file, line, ""}, Log::Type::Client, Log::Level::Error, "NativeScript", msg ? msg : "");
	}
	static float API_GetDeltaTime() {
		return Time::GetDeltaTime();
	}
#if FUNKE_WITH_2D
	static void API_GetPosition(uint32_t entityID, float* x, float* y) {
		Scene* scene = ScriptEngine::GetScene();
		if (!scene) { *x = 0; *y = 0; return; }
		auto handle = static_cast<EntityHandle>(entityID);
		if (!scene->HasComponent<Transform2DComponent>(handle)) { *x = 0; *y = 0; return; }
		const Vec2 position = ScriptTransform2D::GetCurrentWorld(*scene, handle, scene->GetComponent<Transform2DComponent>(handle)).Position;
		*x = position.x; *y = position.y;
	}
	static void API_SetPosition(uint32_t entityID, float x, float y) {
		Scene* scene = ScriptEngine::GetScene();
		if (!scene) return;
		auto handle = static_cast<EntityHandle>(entityID);
		if (!scene->HasComponent<Transform2DComponent>(handle)) return;
		ScriptTransform2D::SetWorldPosition(*scene, handle, scene->GetComponent<Transform2DComponent>(handle), { x, y });
	}
	static float API_GetRotation(uint32_t entityID) {
		Scene* scene = ScriptEngine::GetScene();
		if (!scene) return 0.0f;
		auto handle = static_cast<EntityHandle>(entityID);
		if (!scene->HasComponent<Transform2DComponent>(handle)) return 0.0f;
		return scene->GetComponent<Transform2DComponent>(handle).Rotation;
	}
	static void API_SetRotation(uint32_t entityID, float rot) {
		Scene* scene = ScriptEngine::GetScene();
		if (!scene) return;
		auto handle = static_cast<EntityHandle>(entityID);
		if (!scene->HasComponent<Transform2DComponent>(handle)) return;
		scene->GetComponent<Transform2DComponent>(handle).Rotation = rot;
	}
#else
	// NativeEngineAPI keeps its layout without the 2D module; transforms read as zero.
	static void API_GetPosition(uint32_t, float* x, float* y) { *x = 0; *y = 0; }
	static void API_SetPosition(uint32_t, float, float) {}
	static float API_GetRotation(uint32_t) { return 0.0f; }
	static void API_SetRotation(uint32_t, float) {}
#endif

	static NativeEngineAPI s_EngineAPI = {
		API_LogInfo, API_LogWarn, API_LogError,
		API_GetDeltaTime,
		API_GetPosition, API_SetPosition,
		API_GetRotation, API_SetRotation
	};

	std::string NativeFields::detail::ComponentName(const std::type_info& type) {
		std::string result;
		SceneManager::GetComponentRegistryOrBuiltIn().ForEachComponentInfo([&](std::type_index id, const ComponentInfo& info) {
			if (id == std::type_index(type)) result = info.displayName;
		});
		return result;
	}

	std::string NativeFields::detail::EntityId(const Entity& entity) {
		if (!entity.IsValid() || !entity.GetScene()) return {};
		const auto id = entity.GetScene()->GetEntityPersistentID(entity.GetHandle());
		return id ? std::to_string(id) : std::string();
	}

	bool NativeFields::detail::ResolveEntity(const NativeScript& script, std::string_view text, Entity& result) {
		if (text.empty() || text == "0") {
			result = Entity::Null;
			return true;
		}
		uint64_t id = 0;
		auto* scene = script.GetScene();
		EntityHandle handle = entt::null;
		if (!scene || !ParseNumber(text, id) || !scene->TryResolveEntityRef(id, handle)) return false;
		result = scene->GetEntity(handle);
		return true;
	}

	const NativeEngineAPI& NativeScriptHost::GetEngineAPI() { return s_EngineAPI; }

	namespace {
		using NativeCreateFn = NativeScript* (*)(const char*);
		using NativeDestroyFn = void (*)(NativeScript*);
		using NativeHasFn = int (*)(const char*);
		using NativeInitFn = void (*)(void* engineAPI);
		using NativeAbiFn = uint32_t (*)();
		constexpr uint32_t k_MaxNativeFields = 4096;
		constexpr uint32_t k_MaxNativeFieldBytes = 4 * 1024 * 1024;

		bool ReadNativeField(const NativeScriptField& field, const NativeScript* script, std::string& out) {
			if (!field.Get) return false;
			const uint32_t required = field.Get(script, nullptr, 0);
			if (required == 0 || required > k_MaxNativeFieldBytes) return false;
			std::vector<char> buffer(required, '\0');
			if (field.Get(script, buffer.data(), required) != required || buffer.back() != '\0') return false;
			out.assign(buffer.data(), required - 1);
			return true;
		}

		std::filesystem::path NormalizeLibraryPath(const std::string& dllPath)
		{
			std::error_code ec;
			const std::filesystem::path sourcePath = std::filesystem::path(dllPath);
			if (std::filesystem::exists(sourcePath, ec)) {
				const std::filesystem::path canonicalPath = std::filesystem::weakly_canonical(sourcePath, ec);
				if (!ec) {
					return canonicalPath;
				}
			}

			return sourcePath.lexically_normal();
		}

		std::filesystem::path CreateShadowCopyPath(const std::filesystem::path& sourcePath)
		{
			std::error_code ec;
			std::filesystem::path shadowDirectory = std::filesystem::temp_directory_path(ec);
			if (ec || shadowDirectory.empty()) {
				shadowDirectory = sourcePath.parent_path();
			}

			shadowDirectory /= "FunkeNativeScriptHost";
			std::filesystem::create_directories(shadowDirectory, ec);

			const auto uniqueStamp = std::chrono::steady_clock::now().time_since_epoch().count();
			return shadowDirectory / (sourcePath.stem().string() + "-" + std::to_string(uniqueStamp) + sourcePath.extension().string());
		}

		// In the registry context, which EnTT destroys after the pools.
		struct KeptScriptLibraries {
			std::vector<std::shared_ptr<void>> Libraries;
		};

		void UnloadLibraryHandle(void* dllHandle)
		{
			Platform::UnloadSharedLibrary(dllHandle);
		}

		void RemoveShadowCopy(const std::filesystem::path& shadowPath)
		{
			if (shadowPath.empty()) {
				return;
			}

			std::error_code ec;
			std::filesystem::remove(shadowPath, ec);
#ifdef _WIN32
			std::filesystem::remove(std::filesystem::path(shadowPath).replace_extension(".pdb"), ec);
#endif
		}

		// Renamed (was TryInvokeNativeHostCallback) to match what it actually does:
		// the body unconditionally called OnDestroy regardless of the passed
		// callback name, so the parameter was a misleading lie.
		bool TryInvokeOnDestroy(NativeScript* script)
		{
			try {
				script->OnDestroy();
				return true;
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("NativeScriptHost", "Native script failed during OnDestroy: {}", e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("NativeScriptHost", "Native script failed during OnDestroy with an unknown exception");
			}

			return false;
		}
	}

	bool NativeScriptHost::LoadDLL(const std::string& dllPath)
	{
		if (m_CallbackDepth != 0 || m_DestroyingAll) {
			FNK_CORE_WARN_TAG("NativeScriptHost", "Cannot reload native scripts from a native script constructor or teardown callback.");
			return false;
		}
		const std::filesystem::path sourcePath = NormalizeLibraryPath(dllPath);
		if (!std::filesystem::exists(sourcePath))
		{
			FNK_CORE_ERROR_TAG("NativeScriptHost", "Failed to load DLL: {}", sourcePath.string());
			return false;
		}

		// Sweep stale shadow copies from prior crashed/partial reloads before creating a new one.
		{
			std::error_code sweepErr;
			std::filesystem::path shadowDirectory = std::filesystem::temp_directory_path(sweepErr);
			if (!sweepErr && !shadowDirectory.empty()) {
				shadowDirectory /= "FunkeNativeScriptHost";
				if (std::filesystem::exists(shadowDirectory, sweepErr)) {
					const std::string targetStem = sourcePath.stem().string();
					for (const auto& entry : std::filesystem::directory_iterator(shadowDirectory, sweepErr)) {
						if (sweepErr) break;
						const std::filesystem::path& entryPath = entry.path();
						if (entryPath == m_LoadedDllPath || entryPath.extension() != sourcePath.extension()) {
							continue; // never delete the currently-loaded DLL
						}
						const std::string entryStem = entryPath.stem().string();
						// Stem looks like "<originalStem>-<timestamp>"; match prefix.
						if (entryStem.rfind(targetStem + "-", 0) != 0) {
							continue;
						}
						std::error_code removeErr;
						if (std::filesystem::remove(entryPath, removeErr)) {
#ifdef _WIN32
							std::filesystem::remove(std::filesystem::path(entryPath).replace_extension(".pdb"), removeErr);
#endif
						}
						// Best-effort: ignore failures (file still locked by another process).
					}
				}
			}
		}

		const std::filesystem::path shadowPath = CreateShadowCopyPath(sourcePath);
		std::error_code copyError;
		std::filesystem::copy_file(sourcePath, shadowPath, std::filesystem::copy_options::overwrite_existing, copyError);
		if (copyError)
		{
			FNK_CORE_ERROR_TAG("NativeScriptHost", "Failed to create DLL shadow copy '{}': {}", shadowPath.string(), copyError.message());
			return false;
		}

#ifdef _WIN32
		const auto symbols = std::filesystem::path(sourcePath).replace_extension(".pdb");
		if (std::filesystem::is_regular_file(symbols, copyError)) {
			std::filesystem::copy_file(symbols, std::filesystem::path(shadowPath).replace_extension(".pdb"), copyError);
			if (copyError) FNK_CORE_WARN_TAG("NativeScriptHost", "Could not stage debugger symbols: {}", copyError.message());
		}
#endif
		void* newDllHandle = nullptr;

		std::string loadError;
		newDllHandle = Platform::LoadSharedLibrary(shadowPath, &loadError);
		if (!newDllHandle)
		{
			FNK_CORE_ERROR_TAG("NativeScriptHost", "Failed to load shared library '{}': {}", sourcePath.string(), loadError);
			RemoveShadowCopy(shadowPath);
			return false;
		}

		auto getSymbol = [newDllHandle](const char* name) -> void* {
			return Platform::GetSharedLibrarySymbol(newDllHandle, name);
		};

		NativeCreateFn newCreateFn = reinterpret_cast<NativeCreateFn>(getSymbol("FunkeCreateScript"));
		NativeDestroyFn newDestroyFn = reinterpret_cast<NativeDestroyFn>(getSymbol("FunkeDestroyScript"));
		NativeHasFn newHasFn = reinterpret_cast<NativeHasFn>(getSymbol("FunkeHasScript"));
		NativeAbiFn abiFn = reinterpret_cast<NativeAbiFn>(getSymbol("FunkeNativeScriptAbiVersion"));
		const uint32_t suppliedAbi = abiFn ? abiFn() : 0;
		if (!abiFn || suppliedAbi != k_NativeScriptAbiVersion) {
			FNK_CORE_ERROR_TAG("NativeScriptHost", "Native script ABI mismatch in '{}': expected {}, received {}. Rebuild the project's NativeScripts CMake target using this engine's SDK and the matching build configuration, then retry.",
				sourcePath.string(), k_NativeScriptAbiVersion, abiFn ? std::to_string(suppliedAbi) : "missing FunkeNativeScriptAbiVersion export");
			UnloadLibraryHandle(newDllHandle);
			RemoveShadowCopy(shadowPath);
			return false;
		}

		if (!newCreateFn || !newDestroyFn)
		{
			FNK_CORE_ERROR_TAG("NativeScriptHost",
				"DLL '{}' missing required exports: {}{}. Rebuild the project's NativeScripts CMake target using this engine's SDK, then retry.",
				sourcePath.string(), newCreateFn ? "" : "FunkeCreateScript ", newDestroyFn ? "" : "FunkeDestroyScript");
			UnloadLibraryHandle(newDllHandle);
			RemoveShadowCopy(shadowPath);
			return false;
		}

		// Pass engine API to the DLL so scripts can call engine functions
		NativeInitFn initFn = reinterpret_cast<NativeInitFn>(getSymbol("FunkeInitialize"));
		if (initFn)
			initFn(&s_EngineAPI);

		UnloadDLL();

		m_Library = std::shared_ptr<void>(newDllHandle, [shadowPath](void* handle) {
			UnloadLibraryHandle(handle);
			RemoveShadowCopy(shadowPath);
		});
		m_CreateFn = newCreateFn;
		m_DestroyFn = newDestroyFn;
		m_HasFn = newHasFn;
		m_NameFn = reinterpret_cast<NameFn>(getSymbol("FunkeNativeScriptName"));
		m_DllPath = sourcePath.string();
		m_LoadedDllPath = shadowPath;
		++m_LoadGeneration;
		if (this == &ScriptSystem::GetNativeHost()) ScriptSystemInternal::RestoreNativeObjects();

		FNK_CORE_INFO_TAG("NativeScriptHost", "Loaded native script DLL: {}", sourcePath.string());
		return true;
	}

	void NativeScriptHost::LoadLinkedScripts()
	{
		LoadLinkedScripts(NativeScriptRegistry::Create,
			[](NativeScript* script) { delete script; },
			[](const char* name) { return NativeScriptRegistry::Has(name) ? 1 : 0; },
			NativeScriptRegistry::NameAt);
	}

	void NativeScriptHost::LoadLinkedScripts(CreateFn create, DestroyFn destroy, HasFn has, NameFn name)
	{
		if (m_CallbackDepth || m_DestroyingAll) return;
		UnloadDLL();
		g_EngineAPI = &s_EngineAPI;
		m_CreateFn = create;
		m_HasFn = has;
		m_DestroyFn = destroy;
		m_NameFn = name;
		m_DllPath.clear();
		++m_LoadGeneration;
		if (this == &ScriptSystem::GetNativeHost()) ScriptSystemInternal::RestoreNativeObjects();
	}

	std::vector<std::string> NativeScriptHost::RegisteredClasses(std::string_view prefix) const
	{
		std::vector<std::string> result;
		if (m_NameFn) {
			for (uint32_t i = 0; const char* name = m_NameFn(i); ++i) {
				if (std::string_view(name).starts_with(prefix)) result.emplace_back(name);
			}
		}
		return result;
	}

	std::string NativeScriptHost::FieldJson(const std::string& className, const NativeScript* instance)
	{
		auto rows = Json::Value::MakeArray();
		for (const auto& field : GetFieldDefinitions(className)) {
			auto row = Json::Value::MakeObject();
			std::string value = field.DefaultValue;
			if (instance && !GetFieldValue(instance, field.Name, value) && className.starts_with("cpp:data:")) return {};
			row.AddMember("name", field.Name);
			row.AddMember("type", field.Type == PropertyType::ComponentRef ? "component:" + field.ComponentType : std::string(ToString(field.Type)));
			row.AddMember("displayName", field.DisplayName);
			row.AddMember("value", value);
			row.AddMember("tooltip", field.Tooltip);
			row.AddMember("headerContent", field.Header);
			row.AddMember("headerSize", field.HeaderSize);
			row.AddMember("hasSpace", field.Space > 0);
			row.AddMember("spaceHeight", field.Space);
			row.AddMember("hasEnabledIf", !field.EnabledIfField.empty());
			row.AddMember("enabledIfField", field.EnabledIfField);
			row.AddMember("enabledIfValue", field.EnabledIfValue);
			if (field.ItemType != PropertyType::None) row.AddMember("itemType", std::string(ToString(field.ItemType)));
			if (!field.ItemFields.empty()) {
				row.AddMember("itemType", "object");
				auto items = Json::Value::MakeArray();
				for (const auto& [name, type] : field.ItemFields) {
					auto item = Json::Value::MakeObject();
					item.AddMember("name", name);
					item.AddMember("type", std::string(ToString(type)));
					items.Append(std::move(item));
				}
				row.AddMember("itemFields", std::move(items));
			}
			row.AddMember("readOnly", field.ReadOnly);
			row.AddMember("hasClamp", field.HasClamp);
			row.AddMember("clampMin", field.ClampMin);
			row.AddMember("clampMax", field.ClampMax);
			if (field.Enum) {
				auto options = Json::Value::MakeArray();
				for (const auto& option : field.Enum->Options) {
					auto item = Json::Value::MakeObject();
					item.AddMember("name", option.Name);
					item.AddMember("value", option.Value);
					options.Append(std::move(item));
				}
				row.AddMember("enumOptions", std::move(options));
				row.AddMember("enumIsFlags", field.Enum->IsFlags);
			}
			rows.Append(std::move(row));
		}
		return Json::Stringify(rows);
	}

	void NativeScriptHost::UnloadDLL()
	{
		if (m_CallbackDepth != 0 || m_DestroyingAll) return;
		if (IsLoaded() && this == &ScriptSystem::GetNativeHost()) {
			++m_CallbackDepth;
			ScriptSystemInternal::PrepareNativeObjectReload();
			--m_CallbackDepth;
		}
		DestroyAllInstances();
		m_FieldDefinitions.clear();

		m_Library.reset();
		m_CreateFn = nullptr;
		m_DestroyFn = nullptr;
		m_HasFn = nullptr;
		m_NameFn = nullptr;
		m_LoadedDllPath.clear();
		++m_LoadGeneration;
	}

	void NativeScriptHost::KeepLibraryFor(Scene& scene) const
	{
		if (!m_Library) return;
		auto& context = scene.GetRegistry().ctx();
		auto* kept = context.find<KeptScriptLibraries>();
		if (!kept) kept = &context.emplace<KeptScriptLibraries>();
		if (std::find(kept->Libraries.begin(), kept->Libraries.end(), m_Library) == kept->Libraries.end()) {
			kept->Libraries.push_back(m_Library);
		}
	}

	bool NativeScriptHost::IsLiveInstance(const NativeScript* script) const
	{
		return script && m_LiveOrder.contains(script);
	}

	bool NativeScriptHost::Reload()
	{
		if (m_DllPath.empty()) return false;
		return LoadDLL(m_DllPath);
	}

	NativeScript* NativeScriptHost::CreateInstance(
		const std::string& className, EntityHandle entity, Scene* scene)
	{
		if (!m_CreateFn || m_DestroyingAll) return nullptr;
		NativeScript* script = nullptr;
		++m_CallbackDepth;
		try {
			script = m_CreateFn(className.c_str());
		} catch (const std::exception& error) {
			FNK_CORE_ERROR_TAG("NativeScriptHost", "Native script '{}' constructor failed: {}", className, error.what());
		} catch (...) {
			FNK_CORE_ERROR_TAG("NativeScriptHost", "Native script '{}' constructor failed with an unknown exception", className);
		}
		--m_CallbackDepth;
		if (!script) return nullptr;

		script->m_Entity = entity;
		script->m_Scene = scene;
		m_LiveInstances.emplace(++m_LastInstance, script);
		m_LiveOrder[script] = m_LastInstance;
		return script;
	}

	void NativeScriptHost::DestroyInstance(NativeScript* script)
	{
		if (!script) return;

		// Erase BEFORE OnDestroy: re-entrant calls (DestroyAllInstances, Reload) from within OnDestroy would otherwise double-destroy this pointer.
		const auto it = m_LiveOrder.find(script);
		if (it == m_LiveOrder.end()) return;
		m_LiveInstances.erase(it->second);
		m_LiveOrder.erase(it);
		++m_CallbackDepth;

		CancelCoroutines(script);
		TryInvokeOnDestroy(script);

		script->m_Entity = entt::null;
		script->m_Scene = nullptr;

		if (m_DestroyFn)
			m_DestroyFn(script);
		--m_CallbackDepth;
	}

	uint64_t NativeCoroutines::Run(NativeScript* owner, Coroutine routine) {
		return ScriptSystem::GetNativeHost().RunCoroutine(owner, std::move(routine));
	}

	void NativeCoroutines::Cancel(NativeScript* owner, uint64_t id) {
		ScriptSystem::GetNativeHost().CancelCoroutines(owner, id);
	}

	struct NativeScriptHost::Routine {
		NativeScript* Owner;
		Coroutine Task;
		bool Running = false;
	};

	uint64_t NativeScriptHost::RunCoroutine(NativeScript* owner, Coroutine routine) {
		if (!routine.m_Handle || !IsLiveInstance(owner) || m_DestroyingAll) return 0;
		const auto id = ++m_LastRoutine;
		auto task = std::make_shared<Routine>(Routine{owner, std::move(routine)});
		m_Routines.push_back({ id, task });
		m_RoutinesByOwner[owner].insert(id);
		StepRoutine(id, std::move(task), true);
		return id;
	}

	NativeScriptHost::RoutineSlot* NativeScriptHost::FindRoutine(uint64_t id) {
		const auto it = std::lower_bound(m_Routines.begin(), m_Routines.end(), id,
			[](const RoutineSlot& slot, uint64_t value) { return slot.Id < value; });
		return it != m_Routines.end() && it->Id == id && it->Task ? &*it : nullptr;
	}

	void NativeScriptHost::RemoveRoutine(uint64_t id) {
		RoutineSlot* slot = FindRoutine(id);
		if (!slot) return;
		// Destroyed last: destructors of locals in the frame can start or stop other coroutines.
		const std::shared_ptr<Routine> removed = std::move(slot->Task);
		slot->Task = nullptr;
		++m_FinishedRoutines;
		if (const auto owner = m_RoutinesByOwner.find(removed->Owner); owner != m_RoutinesByOwner.end()) {
			owner->second.erase(id);
			if (owner->second.empty()) m_RoutinesByOwner.erase(owner);
		}
		CompactRoutines();
	}

	void NativeScriptHost::CompactRoutines() {
		// The pump walks the list by index. Waiting for a share of it keeps many removals from being quadratic.
		if (m_PumpDepth != 0 || m_FinishedRoutines * 4 <= m_Routines.size()) return;
		std::erase_if(m_Routines, [](const RoutineSlot& slot) { return !slot.Task; });
		m_FinishedRoutines = 0;
	}

	void NativeScriptHost::CancelCoroutines(NativeScript* owner, uint64_t id) {
		if (id) {
			const RoutineSlot* slot = FindRoutine(id);
			if (slot && slot->Task->Owner == owner) RemoveRoutine(id);
			return;
		}
		// Looked up again each time: a cancelled frame can itself stop or start coroutines.
		for (auto it = m_RoutinesByOwner.find(owner); it != m_RoutinesByOwner.end(); it = m_RoutinesByOwner.find(owner)) {
			RemoveRoutine(*it->second.begin());
		}
	}

	// `routine` keeps the frame alive if the script stops itself while it is running.
	void NativeScriptHost::StepRoutine(uint64_t id, std::shared_ptr<Routine> routine, bool initial) {
		struct CallbackGuard {
			uint32_t& Depth;
			~CallbackGuard() { --Depth; }
		} guard{++m_CallbackDepth};
		auto handle = routine->Task.m_Handle;
		auto& promise = handle.promise();
		using Phase = Coroutine::promise_type::Phase;
		routine->Running = true;
		try {
			std::optional<ScriptSystemInternal::ScriptSceneScope> scope;
			if (auto* scene = routine->Owner->GetScene()) scope.emplace(*scene);
			if (initial || promise.Next != Phase::Predicate || promise.Predicate()) {
				promise.Predicate = {};
				if (FindRoutine(id)) handle.resume();
				if (handle.done()) {
					RemoveRoutine(id);
					if (promise.Error) std::rethrow_exception(promise.Error);
				}
			}
		} catch (const std::exception& e) {
			RemoveRoutine(id);
			FNK_CORE_ERROR_TAG("NativeScript", "Coroutine {} failed: {}", id, e.what());
		} catch (...) {
			RemoveRoutine(id);
			FNK_CORE_ERROR_TAG("NativeScript", "Coroutine {} failed", id);
		}
		routine->Running = false;
	}

	void NativeScriptHost::PumpCoroutines(bool fixed, float deltaTime) {
		using Phase = Coroutine::promise_type::Phase;
		// Coroutines started meanwhile are appended behind `count` and wait for the next pump.
		const size_t count = m_Routines.size();
		++m_PumpDepth;
		for (size_t i = 0; i < count; ++i) {
			const RoutineSlot& slot = m_Routines[i];
			if (!slot.Task || slot.Task->Running) continue;
			auto& promise = slot.Task->Task.m_Handle.promise();
			if (fixed != (promise.Next == Phase::Fixed)) continue;
			if (promise.Next == Phase::Update && promise.Frames > 1) { --promise.Frames; continue; }
			if (promise.Next == Phase::Time && (promise.Seconds -= deltaTime) > 0) continue;
			StepRoutine(slot.Id, slot.Task, false);
		}
		--m_PumpDepth;
		CompactRoutines();
	}

	void NativeScriptHost::DestroyAllInstances()
	{
		if (m_DestroyingAll) return;
		m_DestroyingAll = true;
		// Callbacks may remove themselves or another live script; resolve each entry after the callback returns.
		while (!m_LiveInstances.empty()) DestroyInstance(m_LiveInstances.rbegin()->second);
		m_DestroyingAll = false;
	}

	bool NativeScriptHost::HasClass(const std::string& className)
	{
		if (!m_CreateFn) return false;
		if (m_HasFn) return m_HasFn(className.c_str()) != 0;

		NativeScript* test = m_CreateFn(className.c_str());
		if (!test) return false;
		if (m_DestroyFn) m_DestroyFn(test);
		return true;
	}

	std::vector<NativeScriptFieldInfo> NativeScriptHost::GetFieldDefinitions(const std::string& className)
	{
		if (const auto found = m_FieldDefinitions.find(className); found != m_FieldDefinitions.end()) return found->second;
		if (!m_CreateFn || !m_DestroyFn) return {};
		std::vector<NativeScriptFieldInfo> result;
		NativeScript* defaults = nullptr;
		++m_CallbackDepth;
		try {
			defaults = m_CreateFn(className.c_str());
			if (!defaults) {
				--m_CallbackDepth;
				return {};
			}
			uint32_t count = 0;
			const NativeScriptField* fields = defaults->GetFields(&count);
			std::unordered_set<std::string> names;
			if (fields && count <= k_MaxNativeFields) {
				for (uint32_t i = 0; i < count; ++i) {
					const auto& field = fields[i];
					if (!field.Name || !*field.Name || field.Type == PropertyType::None || !names.emplace(field.Name).second) continue;
					NativeScriptFieldInfo info;
					info.Name = field.Name;
					info.DisplayName = field.DisplayName && *field.DisplayName ? field.DisplayName : field.Name;
					info.Tooltip = field.Tooltip ? field.Tooltip : "";
					info.Type = field.Type;
					info.ItemType = field.ItemType;
					info.ComponentType = field.GetComponentType ? field.GetComponentType() : (field.ComponentType ? field.ComponentType : "");
					if (field.Type == PropertyType::ComponentRef && info.ComponentType.empty()) continue;
					info.Header = field.Header ? field.Header : "";
					info.HeaderSize = field.HeaderSize;
					info.Space = field.Space;
					info.EnabledIfField = field.EnabledIfField ? field.EnabledIfField : "";
					info.EnabledIfValue = field.EnabledIfValue ? field.EnabledIfValue : "";
					if (field.GetItemFields) {
						uint32_t size = 0;
						const auto* items = field.GetItemFields(&size);
						if (!items || size > k_MaxNativeFields) continue;
						for (uint32_t j = 0; j < size; ++j)
							info.ItemFields.emplace_back(items[j].Name, items[j].Type);
					}
					info.ReadOnly = field.ReadOnly || !field.Set;
					info.HasClamp = field.HasClamp;
					info.ClampMin = field.ClampMin;
					info.ClampMax = field.ClampMax;
					if (!ReadNativeField(field, defaults, info.DefaultValue)) continue;
					if (field.GetEnumOption) {
						info.Enum = std::make_shared<EnumDescriptor>();
						for (uint32_t index = 0; index < k_MaxNativeFields; ++index) {
							int64_t value = 0;
							const char* name = field.GetEnumOption(index, &value);
							if (!name) break;
							info.Enum->Options.push_back({ name, value });
						}
					}
					result.push_back(std::move(info));
				}
			}
		} catch (const std::exception& error) {
			FNK_CORE_ERROR_TAG("NativeScriptHost", "Cannot inspect native script '{}': {}", className, error.what());
		} catch (...) {
			FNK_CORE_ERROR_TAG("NativeScriptHost", "Cannot inspect native script '{}'", className);
		}
		// Metadata-only instances never enter Start/OnDestroy or the host's live-instance list.
		if (defaults) m_DestroyFn(defaults);
		--m_CallbackDepth;
		m_FieldDefinitions[className] = result;
		return result;
	}

	bool NativeScriptHost::GetFieldValue(const NativeScript* script, const std::string& name, std::string& out) const
	{
		if (!script || !IsLoaded()) return false;
		uint32_t count = 0;
		const auto* fields = script->GetFields(&count);
		if (!fields || count > k_MaxNativeFields) return false;
		for (uint32_t i = 0; i < count; ++i) {
			if (fields[i].Name && name == fields[i].Name) return ReadNativeField(fields[i], script, out);
		}
		return false;
	}

	bool NativeScriptHost::SetFieldValue(NativeScript* script, const std::string& name, const std::string& value) const
	{
		if (!script || !IsLoaded() || value.size() >= k_MaxNativeFieldBytes) return false;
		uint32_t count = 0;
		const auto* fields = script->GetFields(&count);
		if (!fields || count > k_MaxNativeFields) return false;
		for (uint32_t i = 0; i < count; ++i) {
			const auto& field = fields[i];
			if (field.Name && name == field.Name) return !field.ReadOnly && field.Set
				&& field.Set(script, value.data(), static_cast<uint32_t>(value.size()));
		}
		return false;
	}

	std::unordered_map<std::string, std::string> NativeScriptHost::GetFieldValues(const NativeScript* script) const
	{
		std::unordered_map<std::string, std::string> values;
		if (!script || !IsLoaded()) return values;
		uint32_t count = 0;
		const auto* fields = script->GetFields(&count);
		if (!fields || count > k_MaxNativeFields) return values;
		for (uint32_t i = 0; i < count; ++i) {
			std::string value;
			if (fields[i].Name && !fields[i].ReadOnly && ReadNativeField(fields[i], script, value)) {
				values[fields[i].Name] = std::move(value);
			}
		}
		return values;
	}

} // namespace Funke
