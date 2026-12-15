#include "pch.hpp"
#include "Scripting/BoltScriptHost.hpp"
#include "Scripting/Bolt/HostValidation.hpp"
#include "Scripting/Bolt/EmbeddedSources.hpp"
#include "Scripting/Bolt/NativeApi.hpp"
#include "DevTools/DevConsole.hpp"
#include "Scripting/ScriptPreferences.hpp"
#include "Scripting/Bolt/AssetLoads.hpp"
#include "Scripting/Bolt/SceneLoadOwner.hpp"
#include "Scripting/Bolt/Locale.hpp"
#include "Scripting/Bolt/RuntimeTextures.hpp"
#include "Scripting/Bolt/ServiceBindings.hpp"
#include "Scripting/Bolt/SceneQueryBorrow.hpp"
#include "Scripting/Bolt/EntityScriptSource.hpp"
#include "Scripting/Bolt/ConsoleSource.hpp"
#include "Scripting/Bolt/PlayResetSource.hpp"
#include "Scripting/Bolt/InspectorSource.hpp"
#include "Scripting/Bolt/ComponentSource.hpp"
#include "Scripting/Bolt/NativeStructSource.hpp"
#include "Scripting/Bolt/JobQuerySource.hpp"
#include "Scripting/Bolt/JobModule.hpp"
#include "Scripting/Bolt/CommandBuffer.hpp"
#include "Scripting/Bolt/CoroutineSource.hpp"
#include <set>
#include "Jobs/ParallelFor.hpp"
#include "Scene/Entity.hpp"
#include "Scene/DynamicComponentStorage.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptEntityReference.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/SceneExecutionContext.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptSystem.hpp"
#include <deque>
#include <map>
#include "Scripting/NativeEngineAPI.hpp"
#include "Scripting/NativeScriptHost.hpp"
#include "Scripting/ScriptInstance.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Core/Platform.hpp"
#include "Core/Application.hpp"
#include "Core/Engine.hpp"
#include "Core/EngineModules.hpp"
#if FUNKE_WITH_2D
#include "Scripting/ScriptTransform2D.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#endif
#include "Project/ProjectManager.hpp"
#if FUNKE_WITH_RENDER
#include "Core/Input.hpp"
#endif
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <unordered_map>

#include "Scripting/Bolt/AotExport.hpp"

namespace Funke::BoltScriptHost {
	namespace {
		const std::string_view k_CoroutineNamespace = EmbeddedSources::Coroutines;
		const std::string_view k_ComponentNamespace = EmbeddedSources::ComponentNamespace;
        struct CompilerAPI {
			void* Library = nullptr;
            std::filesystem::path LibraryPath;
            decltype(&bolt_compiler_bind_submit) BindSubmit = nullptr;
            decltype(&bolt_module_visit_layout) VisitLayout = nullptr;
			decltype(&bolt_compiler_create) Create = nullptr;
            decltype(&bolt_compiler_create_with_llvm) CreateWithLlvm = nullptr;
            bool LoggedProfile = false;
			decltype(&bolt_compiler_bind_pointer) BindPointer = nullptr;
            decltype(&bolt_compiler_destroy) Destroy = nullptr;
			decltype(&bolt_compiler_compile) Compile = nullptr;
			decltype(&bolt_compiler_compile_sources) CompileSources = nullptr;
			decltype(&bolt_compiler_set_library_sources) SetLibrarySources = nullptr;
			decltype(&bolt_compiler_visit_fields) VisitFields = nullptr;
			decltype(&bolt_compiler_load) Load = nullptr;
			decltype(&bolt_module_release) Release = nullptr;
			decltype(&bolt_compiler_run) Run = nullptr;
			decltype(&bolt_compiler_run_persistent) RunPersistent = nullptr;
            decltype(&bolt_module_run_persistent_batch) RunBatch = nullptr;
            decltype(&bolt_compiler_version) Version = nullptr;

			bool Open(std::string& error) {
				if (Library) return true;
				if (!EngineModules::IsActive(EngineModule::Bolt)) {
					error = "Bolt scripting is off for this project; enable " + std::string(EngineModules::k_IdBolt)
						+ " in Package Manager > Engine Modules";
					return false;
				}
				const auto path = FindCompilerLibrary();
				if (path.empty()) {
					error = "Install the Bolt desktop SDK or set BOLT_SDK_ROOT to its directory";
					return false;
				}
				LibraryPath=path;
                Library = Platform::LoadSharedLibrary(path, &error);
				if (!Library) return false;
				auto bind = [this](auto& function, const char* name) {
					function = reinterpret_cast<std::decay_t<decltype(function)>>(Platform::GetSharedLibrarySymbol(Library, name));
					return function != nullptr;
				};
				bind(Version,"bolt_compiler_version");
                bind(CreateWithLlvm, "bolt_compiler_create_with_llvm");
                bind(VisitLayout,"bolt_module_visit_layout");
                bind(BindSubmit,"bolt_compiler_bind_submit");
                bind(BindPointer, "bolt_compiler_bind_pointer");
                bind(RunPersistent, "bolt_compiler_run_persistent");
                bind(RunBatch,"bolt_module_run_persistent_batch");
				bind(CompileSources, "bolt_compiler_compile_sources");
				bind(SetLibrarySources, "bolt_compiler_set_library_sources");
				bind(VisitFields, "bolt_compiler_visit_fields");
				decltype(&bolt_compiler_host_abi) abi = nullptr;
				if (bind(abi, "bolt_compiler_host_abi") && abi() == BOLT_COMPILER_HOST_ABI
					&& bind(Create, "bolt_compiler_create") && bind(Destroy, "bolt_compiler_destroy")
					&& bind(Compile, "bolt_compiler_compile") && bind(Load, "bolt_compiler_load")
					&& bind(Release, "bolt_module_release") && bind(Run, "bolt_compiler_run")) return true;
				error = "Incompatible Bolt compiler host ABI at " + Path::ToUtf8(path);
				Platform::UnloadSharedLibrary(Library);
				Library = nullptr;
				return false;
			}
		};

		struct AttachmentHash {
			size_t operator()(const std::pair<const Scene*, uint32_t>& key) const noexcept {
				return std::hash<const Scene*>{}(key.first) ^ std::hash<uint32_t>{}(key.second);
			}
		};

		struct Program {
#ifdef FUNKE_BOLT_AOT
            int (*AotRun)() = nullptr;
#endif
            std::shared_ptr<JobImage> Jobs;
			BoltCompiler* Compiler = nullptr;
			std::string Path;
			std::string Error;
            std::string ScriptClassName;
			std::filesystem::file_time_type Modified{};
			bool EntityScript = false;
            bool HotReloadState = false;
            bool HasPlayReset = false;
            uint64_t ResetEpoch = 0;
            std::unordered_map<uint64_t, std::string> ReloadStates;
			bool ComponentOnly = false;
            bool UiEvents = false;
            bool SceneLoads = false;
            bool InheritsEmptyUpdate = false;
			std::vector<Field> Fields;
			std::unordered_map<std::pair<const Scene*, uint32_t>, uint64_t, AttachmentHash> Attachments;
			std::vector<uint64_t> FreeAttachments;
			std::vector<void*> UpdateSlots;
            std::vector<uint8_t> ReadySlots, WatchedSlots;
            std::vector<uint32_t> DispatchTokens;
			uint64_t NextAttachment = 1;
			bool Active = false;
			bool ReportedRunError = false;
		};

		struct ConsoleRegistration { Program* Module; std::string Description, Usage = "[args...]"; };
        std::unordered_map<std::string, ConsoleRegistration> s_ConsoleCommands, s_ConsoleAttributes;
        thread_local void** s_ActiveConsoleBridge = nullptr;
        uint64_t ConsoleIo(uint64_t, void*, void*) noexcept;
        uint64_t ConsoleExecute(uint64_t, void*, void*) noexcept;
        void ReleaseConsoleCommands(Program* program) {
            auto owned = [=](const auto& item) { return item.second.Module == program; };
            std::erase_if(s_ConsoleCommands, owned);
            std::erase_if(s_ConsoleAttributes, owned);
        }
        struct DispatchSlot {
            Scene* Owner;
            uint32_t Entity;
            const std::string* Identity;
            Program* Module;
            uint64_t Attachment;
        };
        std::vector<DispatchSlot> s_DispatchSlots;
        std::vector<uint32_t> s_FreeDispatchSlots;

        struct CachedSchema {
			std::string Path;
			std::filesystem::file_time_type Modified{};
			std::vector<Field> Fields;
		};
        struct DataInstance {
            std::string Script;
            std::unordered_map<std::string, std::string> Values;
            std::unordered_map<std::string, Json::Value> EnumOptions;
        };
        std::unordered_map<uint64_t, DataInstance> s_DataAssets;
        uint64_t DataAssetAccess(uint64_t operation, uint64_t guid);
		std::unordered_map<std::string, CachedSchema> s_Schemas;
		CompilerAPI s_API;
		std::unordered_map<std::string, Program> s_Programs;
        uint64_t s_PlayResetEpoch = 0;
        bool s_PlayResetActive = false;
		std::chrono::steady_clock::time_point s_NextPoll;
		std::map<std::string, std::string> s_ComponentSources;
		std::optional<ScriptFileStamps> s_LastScriptFiles;
		std::set<std::string> s_QueuedScripts;
		std::map<std::string, std::string> s_ValidationErrors;

        struct PumpSlot { void* Slot; uint64_t Epoch; float Delta; uint32_t EventId, Watched, Scheduled; };
        static_assert(sizeof(void*)!=8 || (offsetof(PumpSlot,Epoch)==8 && offsetof(PumpSlot,Delta)==16 && offsetof(PumpSlot,EventId)==20));
		struct Frame {
			uint32_t Entity;
			bool Started;
			uint64_t State;
			Event Callback;
			uint64_t Attachment;
			Contact Collision;
			std::string Text;
			const std::string& Path;
			const std::string& Identity;
			const std::vector<Field>& Fields;
			std::vector<uint64_t> QueryResults;
			uint32_t SystemHandle = 0;
			Program* EntityProgram = nullptr;
			void* UpdateSlot = nullptr;
            bool PumpingActive = false;
            PumpSlot Pump{};
            EventData Notification;
            std::string LogFile;
            SceneQueryBorrow QueryBorrows;
		};
		thread_local Frame* s_Frame = nullptr;
		uint64_t RuntimeTextureCall(uint64_t operation, void* request, void* bytes) noexcept {
			return s_Frame ? RuntimeTextures::Call(&s_Frame->Path, operation, request, bytes) : 0;
		}
		uint64_t WriteImage(uint64_t length, void* path, void* bytes) noexcept {
            if (!path || !bytes || !length || length > INT_MAX) return 0;
            try {
                const auto target = Path::FromUtf8(static_cast<const char*>(path));
                if (target.has_parent_path()) std::filesystem::create_directories(target.parent_path());
                const auto* data = static_cast<const uint8_t*>(bytes);
                return File::WriteAllBytes(Path::ToUtf8(target), std::vector<uint8_t>(data, data + length));
            } catch (...) { return 0; }
        }
        uint64_t AssetLoadCall(uint64_t operation, void* args, void*) noexcept {
            const auto* words = static_cast<const uint64_t*>(args);
            return s_Frame ? AssetLoads::Call(&s_Frame->Path, operation, words ? words[0] : 0, words ? static_cast<int>(words[1]) : 0) : 0;
        }
#include "Scripting/Bolt/ScriptReferences.inl"

        struct PendingCall {
			Scene* Owner;
			const std::string& Identity;
			Program& Script;
			Frame Context;
			Scene* EventScene = nullptr;
		};
		thread_local std::deque<PendingCall> s_Pending;

		// Native slots and generated AOT entry points share this host's thread-local frame and callback table.

#include "Scripting/Bolt/HostCallbacks.inl"

#include "Scripting/Bolt/HostBindings.inl"

#include "Scripting/Bolt/ProgramCompiler.inl"

#ifdef FUNKE_BOLT_AOT
        struct AotModule {
            std::string_view Identity;
            uint64_t Guid;
            int (*Run)();
            std::vector<Field> Fields;
        };
#include "FunkeBoltModules.inc"
#endif

#ifdef FNK_PLATFORM_WINDOWS
#include "Scripting/Bolt/WindowsAot.inl"
#endif

        int RunProgram(Program& program, bool persistent, int32_t& code, char* diagnostic, size_t capacity) {
#ifdef FUNKE_BOLT_AOT
            diagnostic[0] = 0;
            code = program.AotRun();
            return BOLT_HOST_OK;
#else
#ifdef FNK_PLATFORM_WINDOWS
            if (program.Jobs && program.Jobs->RunAot) {
                if (!program.Jobs->RunAot(&program.Jobs->Session, persistent, &code)) {
                    snprintf(diagnostic, capacity, "Bolt AOT execution failed in %s", program.Path.c_str());
                    return BOLT_HOST_ERROR;
                }
                return BOLT_HOST_OK;
            }
#endif
            const auto run = persistent ? s_API.RunPersistent : s_API.Run;
            return run(program.Compiler, &code, diagnostic, capacity);
#endif
        }

        bool ResetModulePlayState(const std::string& identity, Program& program) {
            static_assert(static_cast<unsigned>(Event::ResetPlayState) == 64);
            if (!s_PlayResetActive || !program.HasPlayReset || program.ResetEpoch == s_PlayResetEpoch) return true;
            Frame frame{0, false, 0, Event::ResetPlayState, 0, {}, {}, program.Path, identity, program.Fields};
            auto* previous = std::exchange(s_Frame, &frame);
            frame.EntityProgram = &program;
            char diagnostic[2048]{};
            int32_t code = 0;
            const int status = RunProgram(program, true, code, diagnostic, sizeof(diagnostic));
            s_Frame = previous;
            if (status != BOLT_HOST_OK || code) {
                program.Error = "ResetOnPlay failed for " + identity + ": " + diagnostic;
                FNK_ERROR_TAG("Bolt", "{}", program.Error);
                return false;
            }
            program.ResetEpoch = s_PlayResetEpoch;
            return true;
        }

        bool CaptureProgramReloadState(Program& program, std::unordered_map<uint64_t, std::string>& captured, std::string& error) {
            static_assert(static_cast<unsigned>(Event::CaptureReloadState) == 63);
            // A disabled attachment may still be waiting for its first update after a previous reload.
            captured = program.ReloadStates;
            const auto attachments = program.Attachments;
            for (const auto& [owner, attachment] : attachments) {
                if (captured.contains(attachment) || attachment >= program.UpdateSlots.size() || !program.UpdateSlots[attachment])
                    continue;
                auto* scene = const_cast<Scene*>(owner.first);
                const auto entity = static_cast<EntityHandle>(owner.second);
                if (!scene || !scene->IsValid(entity)) continue;
                const auto token = program.DispatchTokens[attachment];
                if (token >= s_DispatchSlots.size() || !s_DispatchSlots[token].Identity) continue;
                const auto& identity = *s_DispatchSlots[token].Identity;
                Frame frame{owner.second, true, 0, Event::CaptureReloadState, attachment, {}, {}, program.Path, identity, program.Fields};
                frame.EntityProgram = &program;
                frame.UpdateSlot = program.UpdateSlots[attachment];
                SceneExecutionScope scope(*scene);
                auto* previousScene = ScriptEngine::GetScene();
                auto* previousFrame = s_Frame;
                ScriptEngine::SetScene(scene);
                s_Frame = &frame;
                char diagnostic[2048]{};
                int32_t code = 0;
                const int status = RunProgram(program, true, code, diagnostic, sizeof(diagnostic));
                s_Frame = previousFrame;
                ScriptEngine::SetScene(previousScene);
                if (status != BOLT_HOST_OK || code != 0) {
                    error = "Could not capture reload state for " + identity + ": " + diagnostic;
                    return false;
                }
                captured.emplace(attachment, std::move(frame.Text));
            }
            return true;
        }

		#include "Scripting/Bolt/ConsoleCommands.inl"

		bool Refresh(const std::string& identity, Program& program, bool force, ScriptBase expected = ScriptBase::Procedural) {
			const auto path = ResolveAsset(identity);
			std::error_code ec;
			const auto modified = std::filesystem::last_write_time(Path::FromUtf8(path), ec);
			if (!force && path == program.Path && modified == program.Modified) return false;
			program.Path = path;
			program.Modified = modified;
			if (path.empty()) {
                SceneLoads::ReleaseGeneration(&program.Path);
                AssetLoads::ReleaseGeneration(&program.Path);
                RuntimeTextures::ReleaseGeneration(&program.Path);
                ReleaseConsoleCommands(&program);
				program.Error = "Missing Bolt asset " + identity;
				FNK_ERROR_TAG("Bolt", "{}", program.Error);
				program.Active = false;
				return true;
			}
			ScriptBase kind = ScriptBase::Procedural;
			const auto className = ScriptClass(File::ReadAllText(path), kind);
			std::string error;
			if (expected != ScriptBase::Procedural && kind != expected) error = "registered Bolt system changed its base class";
#ifdef FUNKE_BOLT_AOT
            program.EntityScript = kind == ScriptBase::Entity;
            if (const auto* module = FindAotModule(identity)) {
                program.AotRun = module->Run;
                program.Fields = module->Fields;
                auto image = std::make_shared<JobImage>();
                image->Id = module->Guid;
                { std::lock_guard lock(s_JobImagesMutex); s_JobImages[image->Id] = image; }
                program.Jobs = std::move(image);
            } else error = "Missing linked Bolt AOT module";
            if (!error.empty()) {
#else
            bool loaded = false;
            if (error.empty()) {
#ifdef FNK_PLATFORM_WINDOWS
                if (IsWindowsAotPlayer()) {
                    program.EntityScript = kind == ScriptBase::Entity;
                    loaded = LoadWindowsModule(identity, program, error);
                } else
#endif
                loaded = s_API.Open(error) && Compile(s_API, program.Compiler, path, program.EntityScript,
                    program.Fields, error, nullptr, &program);
            }
            if (!loaded) {
#endif
				program.Error = error.starts_with(path) ? error : path + ": " + error;
				FNK_ERROR_TAG("Bolt", "{}", program.Error);
				return true;
			}
			program.ComponentOnly = kind != ScriptBase::Entity && kind != ScriptBase::Procedural;
            program.ScriptClassName = className;
			program.Error.clear();
			program.Active = ResetModulePlayState(identity, program);
			program.ReportedRunError = false;
			return true;
		}
	}

	std::span<const BoltHostBinding> HostBindings() {
		return s_Bindings;
	}

	bool CompileValidationUnits(const std::vector<std::string>& paths, std::string& error,
		const std::vector<ComponentUnit>* projectUnits, const std::filesystem::path& aotDirectory, const CompilerMode& mode) {
		CompilerAPI api;
		if (!api.Open(error)) return false;
		bool valid = true;
		for (const std::string& path : paths) {
			BoltCompiler* compiler = nullptr;
			bool entityScript = false;
			std::vector<Field> fields;
			AotExport aot;
            if (!aotDirectory.empty() && !aot.Open(aotDirectory, path, error)) { valid = false; break; }
            valid = Compile(api, compiler, path, entityScript, fields, error, projectUnits,
                nullptr, false, aotDirectory.empty() ? nullptr : &aot, mode);
			if (compiler) api.Destroy(compiler);
			if (!valid) {
				if (!error.starts_with(path)) error = path + ": " + error;
				break;
			}
		}
		Platform::UnloadSharedLibrary(api.Library);
		return valid;
	}

#ifdef FUNKE_BOLT_AOT
    // The target linker resolves the C imports emitted by Bolt.
#include "FunkeBoltBindings.inc"
    extern "C" void* FkCurrentUpdateSlot(uint64_t a, uint64_t b) { return CurrentUpdateSlot(a, b); }
    extern "C" void* FkJobRows(uint64_t a, uint64_t b) { return JobRows(a, b); }
    extern "C" void* FkNativeStructAddress(uint64_t a, uint64_t b) { return NativeStructAddress(a, b); }
    extern "C" uint64_t FkRunJobRanges(uint64_t n, void* e, void* c) { return RunJobRanges(n,e,c); }
    extern "C" uint64_t FkSubmitJob(uint64_t a, void* b, void* c) { return SubmitJob(a, b, c); }
    extern "C" uint64_t FkRememberUpdateSlot(uint64_t a, void* b, void* c) { return RememberUpdateSlot(a, b, c); }
    extern "C" uint64_t FkNativeInvoke(uint64_t a, void* b, void* c) { return Services::Call(a,b,c); }
    extern "C" uint64_t FkPolygonPoints(uint64_t a, void* b, void* c) { return PolygonPoints(a, b, c); }
    extern "C" uint64_t FkConsoleIo(uint64_t a, void* b, void* c) { return ConsoleIo(a, b, c); }
    extern "C" uint64_t FkConsoleExecute(uint64_t a, void* b, void* c) { return ConsoleExecute(a, b, c); }
    extern "C" uint64_t FkLocale(uint64_t a, void* b, void* c) { return Locales::Call(a, b, c); }
    extern "C" uint64_t FkWriteImage(uint64_t a, void* b, void* c) { return WriteImage(a, b, c); }
    extern "C" uint64_t FkAssetOperation(uint64_t a, void* b, void* c) { return AssetLoadCall(a, b, c); }
    extern "C" uint64_t FkRuntimeTexture(uint64_t a, void* b, void* c) { return RuntimeTextureCall(a, b, c); }
    extern "C" uint64_t FkEcb(uint64_t a, void* b, void* c) { return Commands::Call(a, b, c); }
#endif

    namespace {
        struct CommandAsset {
            std::string Path;
            std::filesystem::file_time_type Stamp{};
            std::vector<DevCommandInfo> Commands;
        };
        std::map<uint64_t, CommandAsset> s_CommandAssets;
        uint64_t s_CommandCatalogVersion = UINT64_MAX;
        std::chrono::steady_clock::time_point s_NextCommandScan;
        void RefreshCommandCatalog() {
            const auto now = std::chrono::steady_clock::now();
            const auto version = AssetRegistry::GetChangeVersion();
            if (version == s_CommandCatalogVersion && now < s_NextCommandScan) return;
            s_CommandCatalogVersion = version;
            s_NextCommandScan = now + std::chrono::milliseconds(250);
            std::unordered_set<uint64_t> present;
            for (const auto& asset : AssetRegistry::GetAssetsByKind(AssetKind::Script)) {
                auto path = Path::FromUtf8(asset.Path);
                if (!ScriptTypeEqualsIgnoreCase(path.extension().string(), ".bolt")) continue;
                present.insert(asset.Id);
                std::error_code ec;
                auto stamp = std::filesystem::last_write_time(path, ec);
                if (ec) continue;
                auto& entry = s_CommandAssets[asset.Id];
                if (entry.Path == asset.Path && entry.Stamp == stamp) continue;
                entry = {asset.Path, stamp};
                auto source = File::ReadAllText(asset.Path);
                if (source.find("DevCommand") == source.npos) continue;
                try {
                    std::vector<ConsoleDeclaration> declarations;
                    BindConsoleAttributes(source, {}, &declarations);
                    for (const auto& declaration : declarations) {
                        Json::Value key, description;
                        if (!Json::TryParse(declaration.NameLiteral, key) || !key.IsString()) continue;
                        auto name = key.AsStringOr();
                        name.erase(0, name.find_first_not_of(" \t\r\n"));
                        name.erase(name.find_last_not_of(" \t\r\n") + 1);
                        if (name.empty()) continue;
                        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                        Json::TryParse(declaration.DescriptionLiteral, description);
                        entry.Commands.push_back({std::move(name), declaration.Usage, description.AsStringOr(), true});
                    }
                } catch (const std::exception& error) { FNK_WARN_TAG("Bolt", "{}: {}", asset.Path, error.what()); }
            }
            std::erase_if(s_CommandAssets, [&](const auto& item) { return !present.contains(item.first); });
        }
    }

    DevCommandResult ExecuteDevCommand(const std::string& name, const std::vector<std::string>& args) {
        if (!s_ConsoleCommands.contains(name) && !s_ConsoleAttributes.contains(name)) {
            RefreshCommandCatalog();
            for (const auto& [guid, asset] : s_CommandAssets) {
                if (std::none_of(asset.Commands.begin(), asset.Commands.end(), [&](const auto& info) { return info.Name == name; })) continue;
                const auto identity = std::to_string(guid);
                auto& program = s_Programs[identity];
                Refresh(identity, program, false);
                if (!program.Active) return DevCommandResult::Error(program.Error);
                // Entering a previously unused image runs its generated attribute registrations
                // before dispatching the first command.
                ConsoleInvocation invocation{name, args};
                auto previousInvocation = std::exchange(s_ConsoleInvocation, &invocation);
                Frame frame{0, true, 0, Event::DevCommand, 0, {}, {}, program.Path, identity, program.Fields};
                frame.EntityProgram = &program;
                auto previousFrame = std::exchange(s_Frame, &frame);
                char diagnostic[2048]{};
                int32_t code = 0;
                const int status = RunProgram(program, true, code, diagnostic, sizeof(diagnostic));
                s_Frame = previousFrame;
                s_ConsoleInvocation = previousInvocation;
                if (status != BOLT_HOST_OK || code != 0) return DevCommandResult::Error(diagnostic);
                return invocation.Result;
            }
        }
        return InvokeConsoleCommand(name, args);
    }
    void AppendDevCommands(std::vector<DevCommandInfo>& commands) {
        auto append = [&](const DevCommandInfo& command) {
            if (std::none_of(commands.begin(), commands.end(), [&](const auto& info) { return info.Name == command.Name; })) commands.push_back(command);
        };
        for (const auto& [name, registration] : s_ConsoleCommands)
            append({name, registration.Usage, registration.Description, true});
        for (const auto& [name, registration] : s_ConsoleAttributes)
            append({name, registration.Usage, registration.Description, true});
        RefreshCommandCatalog();
        for (const auto& [guid, asset] : s_CommandAssets)
            for (const auto& command : asset.Commands) append(command);
    }
    std::string* FrameText() noexcept { return s_Frame ? &s_Frame->Text : nullptr; }

	void UpdateManagedComponents(const char* schema, ManagedFieldAccess access, const std::filesystem::path& root) {
		std::vector<ComponentUnit> next;
		if (schema && access) ReadManagedComponentSchema(schema, next);
		s_ManagedComponentUnits.swap(next);
		s_ManagedFieldAccess = access;
		s_Schemas.clear();
		if (access && !s_ManagedComponentUnits.empty()) {
			for (auto& [identity, program] : s_Programs)
				if (!program.Active && !program.Error.empty()) Refresh(identity, program, true);
		}
		if (root.empty()) return;
		const auto directory = root / ".funke" / "Bolt";
		std::error_code ec;
		if (!std::filesystem::is_directory(directory, ec)) return;
		std::unordered_set<std::string> expected;
		constexpr std::string_view marker = "// Generated by Funke from the project C# assembly.\n";
		std::vector<ComponentUnit> references;
		if (schema && access) ReadManagedComponentSchema(schema, references, true);
		for (const auto& unit : references) {
			const auto filename = "CSharp." + unit.Name + ".bolt";
			expected.insert(filename);
			const auto path = Path::ToUtf8(directory / filename);
			const auto content = std::string(marker) + unit.Source;
			if (!File::Exists(path) || File::ReadAllText(path) != content) File::WriteAllText(path, content);
		}
		for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
			const auto name = Path::ToUtf8(it->path().filename());
			if (name.starts_with("CSharp.") && name.ends_with(".bolt") && !expected.contains(name)
				&& File::ReadAllText(Path::ToUtf8(it->path())).starts_with(marker))
				std::filesystem::remove(it->path(), ec);
		}
	}

	std::string ComponentIdentity(const std::string& name) {
		for (const auto& unit : ComponentUnits()) if (!unit.Managed && unit.Kind == ScriptBase::Component && unit.Name == name) return std::to_string(unit.Guid);
		return {};
	}

	bool IsSystemAsset(const std::string& identity, bool global) {
		const auto path = ResolveAsset(identity);
		if (path.empty()) return false;
		ScriptBase kind = ScriptBase::Procedural;
		ScriptClass(File::ReadAllText(path), kind);
		return kind == (global ? ScriptBase::Global : ScriptBase::Scene);
	}

#include "Scripting/Bolt/SystemDispatch.inl"

	static std::string FieldJson(const std::vector<Field>& fields, const std::unordered_map<std::string,Json::Value>* enumOptions = nullptr) {
		auto array = Json::Value::MakeArray();
		for (const auto& f : fields) {
			auto row = Json::Value::MakeObject();
			std::string tag = f.Type;
			if (tag.starts_with("Vector") || tag == "Color") tag.front() = static_cast<char>(std::tolower(tag.front()));
			row.AddMember("name", f.Name);
			row.AddMember("type", tag);
            if (enumOptions && (tag == "enum" || tag == "flagenum")) {
                auto options = enumOptions->find(f.Name);
                if (options != enumOptions->end()) row.AddMember("enumOptions", options->second);
                row.AddMember("enumIsFlags", tag == "flagenum");
            }
			row.AddMember("displayName", f.DisplayName);
			row.AddMember("value", f.Value);
			row.AddMember("readOnly", f.ReadOnly);
			row.AddMember("tooltip", f.Tooltip);
            row.AddMember("headerContent", f.HeaderContent);
            row.AddMember("headerSize", f.HeaderSize);
            row.AddMember("spaceHeight", f.SpaceHeight);
            row.AddMember("clampMin", f.ClampMin);
            row.AddMember("clampMax", f.ClampMax);
            row.AddMember("hasSpace", f.HasSpace);
            row.AddMember("hasClamp", f.HasClamp);
            row.AddMember("hasEnabledIf", f.HasEnabledIf);
            row.AddMember("enabledIfAny", f.EnabledIfAny);
            row.AddMember("enabledIfField", f.EnabledIfField);
            row.AddMember("enabledIfValue", f.EnabledIfValue);
			array.Append(std::move(row));
		}
		return Json::Stringify(array);
	}

#include "Scripting/Bolt/DataAssets.inl"

	std::string SystemFieldDefinitions(const std::string& identity) {
		auto path = ResolveAsset(identity);
		if (path.empty()) return "[]";
		auto source = File::ReadAllText(path);
		ScriptBase kind = ScriptBase::Procedural;
		FieldList list{ScriptClass(source, kind)};
		if (kind != ScriptBase::Scene) return "[]";
#ifdef FUNKE_BOLT_AOT
        const auto* module = FindAotModule(identity);
        return module ? FieldJson(module->Fields) : "[]";
#endif
#ifdef FNK_PLATFORM_WINDOWS
        if (IsWindowsAotPlayer()) {
            WindowsFields(identity, list.Fields);
            return FieldJson(list.Fields);
        }
#endif
		AddReferences(list, ComponentUnits());
		std::string error;
		if (!s_API.Open(error) || !s_API.VisitFields) return "[]";
		BoltSource unit{path.c_str(), source.data(), source.size()};
		char diagnostic[1024]{};
		if (s_API.VisitFields(&unit, CurrentCompilerMode().Profile, CollectField, &list, diagnostic, sizeof(diagnostic)) != BOLT_HOST_OK) return "[]";
		return FieldJson(list.Fields);
	}

	const char* SystemFields(uint32_t handle) {
		auto found = s_Systems.find(handle);
		if (found == s_Systems.end() || found->second->Module->Running) return "[]";
		auto fields = found->second->Module->Fields;
		auto previous = s_Inspection;
		s_Inspection = {nullptr, &fields};
		InvokeSystem(handle, Event::Inspect);
		s_Inspection = previous;
		static thread_local std::string result;
		result = FieldJson(fields);
		return result.c_str();
	}

#include "Scripting/Bolt/EntityDispatch.inl"

	std::string RebuildErrors() {
		std::string errors;
		for (const auto& [id, error] : s_ValidationErrors) {
			if (!errors.empty()) errors += '\n';
			errors += error;
		}
		for (const auto& [id, program] : s_Programs) {
			if (program.Error.empty()) continue;
			if (!errors.empty()) errors += '\n';
			errors += program.Error;
		}
		for (const auto& [handle, system] : s_Systems) {
			const auto& message = system->Module->Error;
			if (!message.empty()) { if (!errors.empty()) errors += '\n'; errors += message; }
		}
		return errors;
	}

	bool QueueChangedScripts(bool force) {
#ifdef FUNKE_BOLT_AOT
        return false;
#elif defined(FNK_PLATFORM_WINDOWS)
        if (IsWindowsAotPlayer()) return false;
#endif
		if (!EngineModules::IsActive(EngineModule::Bolt)) return false;
		const auto now = std::chrono::steady_clock::now();
		if (!force && now < s_NextPoll) return !s_QueuedScripts.empty();
		s_NextPoll = now + std::chrono::seconds(1);
		std::map<std::string,std::string> sources;
		ScriptFileStamps files;
		for (auto& unit : ComponentUnits(&files)) sources.emplace(unit.Managed ? unit.Path : std::to_string(unit.Guid),std::move(unit.Source));
		if (s_LastScriptFiles) {
			for (const auto& [id, stamp] : files) {
				auto previous = s_LastScriptFiles->find(id);
				if (previous == s_LastScriptFiles->end() || previous->second != stamp) s_QueuedScripts.insert(id);
			}
		}
		std::erase_if(s_ValidationErrors, [&](const auto& entry) { return !files.contains(entry.first); });
		if (sources != s_ComponentSources) {
			s_ComponentSources.swap(sources);
			force = true;
			s_Schemas.clear();
		}
		auto queueLive = [&](const std::string& id, const Program& program) {
			const auto file = files.find(id);
			if (file != files.end()) {
				if (force || file->second.first != program.Path || file->second.second != program.Modified)
					s_QueuedScripts.insert(id);
				return;
			}
			const auto path = ResolveAsset(id);
			std::error_code ec;
			const auto modified = std::filesystem::last_write_time(Path::FromUtf8(path), ec);
			if (force || path != program.Path || modified != program.Modified) s_QueuedScripts.insert(id);
		};
		for (const auto& [id, program] : s_Programs) queueLive(id, program);
		for (const auto& [id, weak] : s_SystemPrograms)
			if (auto program = weak.lock()) queueLive(id, *program);
		if (force) for (const auto& [id, error] : s_ValidationErrors) s_QueuedScripts.insert(id);
		s_LastScriptFiles = std::move(files);
		if (s_QueuedScripts.empty()) RegisterNativeStructs();
		return !s_QueuedScripts.empty();
	}

	bool ReloadQueuedScripts() {
		auto pending = std::exchange(s_QueuedScripts, {});
		if (pending.empty()) return false;
		RegisterNativeStructs();
		for (const auto& id : pending) s_ValidationErrors.erase(id);
		for (auto& [id, program] : s_Programs) {
			if (!pending.contains(id)) continue;
			Refresh(id, program, true);
			if (program.Error.empty())
				s_Coroutines.EraseIf([&](const auto& key) { return !key.SystemHandle && key.Identity == id; });
		}
		std::unordered_set<std::string> reloaded;
		for (const auto& [handle, system] : s_Systems) {
			if (!pending.contains(system->Identity) || reloaded.contains(system->Identity) || system->Module->Running) continue;
			Refresh(system->Identity, *system->Module, true, system->Global ? ScriptBase::Global : ScriptBase::Scene);
			reloaded.insert(system->Identity);
		}
		std::vector<uint32_t> handles;
		for (const auto& [handle, system] : s_Systems)
			if (reloaded.contains(system->Identity) && system->Module->Error.empty()) handles.push_back(handle);
		for (auto handle : handles) {
			const auto found = s_Systems.find(handle);
			if (found == s_Systems.end()) continue;
			auto system = found->second;
			s_Coroutines.EraseIf([handle](const auto& key) { return key.SystemHandle == handle; });
			InvokeSystem(handle, Event::ApplyField);
			if (system->Awake) InvokeSystem(handle, Event::Awake);
			if (system->Enabled) InvokeSystem(handle, Event::Enable);
			if (system->Started) InvokeSystem(handle, Event::Start);
		}
		for (const auto& id : pending) {
			if (s_Programs.contains(id) || reloaded.contains(id)) continue;
			const auto path = ResolveAsset(id);
			std::string error;
			if (!path.empty() && !ValidateFiles({path}, error)) {
				s_ValidationErrors[id] = error;
				FNK_ERROR_TAG("Bolt", "{}", error);
			}
		}
		return true;
	}

	bool PollChanges(bool force) {
		return QueueChangedScripts(force) && ReloadQueuedScripts();
	}

	void Shutdown() {
        s_PlayResetActive = false;
        while (!s_EditorWindows.empty()) CloseEditorWindow(s_EditorWindows.begin()->first);
        s_EditorCatalog.clear();
        s_DataAssets.clear();
        s_DataModules.clear();
		for(auto& [id,program]:s_Programs) CancelProgramCoroutines(program);
		for (auto& [id, program] : s_Programs) {
			if (program.Compiler) s_API.Destroy(program.Compiler);
		}
		s_DispatchSlots.clear();
        s_FreeDispatchSlots.clear();
        s_Programs.clear();
		s_ConsoleCommands.clear();
        s_ConsoleAttributes.clear();
        s_CommandAssets.clear();
        s_CommandCatalogVersion = UINT64_MAX;
		SceneLoads::ReleaseGeneration(nullptr);
		AssetLoads::ReleaseGeneration(nullptr);
		RuntimeTextures::Shutdown();
		s_Schemas.clear();
		s_ComponentSources.clear();
		s_LastScriptFiles.reset();
		s_QueuedScripts.clear();
		s_ValidationErrors.clear();
		s_NextPoll = {};
		if (!s_Systems.empty()) return;
		if (s_API.Library) Platform::UnloadSharedLibrary(s_API.Library);
		s_API = {};
	}

	namespace {
		// Lets the script core reach Bolt through ScriptHosts without naming it.
		class BoltLanguageHost final : public ScriptLanguageHost {
		public:
			ScriptType GetScriptType() const override { return ScriptType::Bolt; }
			std::optional<EngineModule> GetModule() const override { return EngineModule::Bolt; }
			void Shutdown() override { BoltScriptHost::Shutdown(); }
			void EnsureEditorProject(const std::filesystem::path& projectRoot) override { BoltScriptHost::EnsureEditorProject(projectRoot); }

			void Dispatch(ScriptInstance& instance, EntityHandle entity, ScriptHostEvent event, const ScriptHostContact& contact) override {
				BoltScriptHost::Dispatch(instance, entity, event, contact);
			}
			void BroadcastApplicationEvent(ScriptHostEvent event, Scene* source, const ScriptHostEventData& data) override {
				BoltScriptHost::BroadcastApplicationEvent(event, source, data);
			}
			void PumpCoroutines(bool fixed, float deltaTime) override { BoltScriptHost::PumpCoroutines(fixed, deltaTime); }
			bool ResetRegisteredPlayState() override { return BoltScriptHost::ResetRegisteredPlayState(); }
			void RegisterNativeStructs() override { BoltScriptHost::RegisterNativeStructs(); }
			void UpdateManagedComponents(const char* schema, ScriptManagedFieldAccess access, const std::filesystem::path& projectRoot) override {
				BoltScriptHost::UpdateManagedComponents(schema, access, projectRoot);
			}

			bool IsSystemAsset(const std::string& identity, bool global) override { return BoltScriptHost::IsSystemAsset(identity, global); }
			uint32_t CreateSystem(const std::string& identity, Scene* owner, bool global) override {
				return BoltScriptHost::CreateSystem(identity, owner, global);
			}
			bool OwnsSystemHandle(uint32_t handle) const override { return s_Systems.contains(handle); }
			void InvokeSystem(uint32_t handle, ScriptHostEvent event, Scene* source, const ScriptHostEventData& data) override {
				BoltScriptHost::InvokeSystem(handle, event, source, data);
			}
			void ReleaseSystem(uint32_t handle) override { BoltScriptHost::ReleaseSystem(handle); }
			void BroadcastSystems(ScriptHostEvent event) override { BoltScriptHost::BroadcastSystems(event); }
			const char* SystemFields(uint32_t handle) override { return BoltScriptHost::SystemFields(handle); }
			void SetSystemField(uint32_t handle, const char* name, const char* value) override {
				BoltScriptHost::SetSystemField(handle, name, value);
			}

			bool OwnsTypeName(std::string_view typeName) const override { return typeName.starts_with(k_TypePrefix); }
			bool HasDataAssetClass(const std::string& typeName) override { return BoltScriptHost::HasDataAssetClass(typeName); }
			bool CreateDataAsset(const std::string& typeName, uint64_t guid) override { return BoltScriptHost::CreateDataAsset(typeName, guid); }
			bool HasDataAsset(uint64_t guid) override { return BoltScriptHost::HasDataAsset(guid); }
			void DestroyDataAsset(uint64_t guid) override { BoltScriptHost::DestroyDataAsset(guid); }
			std::string GetDataAssetFields(uint64_t guid) override { return BoltScriptHost::GetDataAssetFields(guid); }
			void SetDataAssetField(uint64_t guid, const char* key, const char* value) override {
				BoltScriptHost::SetDataAssetField(guid, key, value);
			}
			std::string AppendDataAssetTypes(const std::string& types) override { return BoltScriptHost::AppendDataAssetTypes(types); }
			std::string AppendEditorWindowTypes(const std::string& types) override { return BoltScriptHost::AppendEditorWindowTypes(types); }
			// Editor windows are registered under the bare name.
			int DrawEditorWindow(std::string_view typeName) override {
				return BoltScriptHost::DrawEditorWindow(std::string(typeName.substr(k_TypePrefix.size())));
			}
			void CloseEditorWindow(std::string_view typeName) override {
				BoltScriptHost::CloseEditorWindow(std::string(typeName.substr(k_TypePrefix.size())));
			}

			DevCommandResult ExecuteDevCommand(const std::string& name, const std::vector<std::string>& args) override {
				return BoltScriptHost::ExecuteDevCommand(name, args);
			}
			void AppendDevCommands(std::vector<DevCommandInfo>& commands) override { BoltScriptHost::AppendDevCommands(commands); }

			bool QueueChangedScripts(bool force) override { return BoltScriptHost::QueueChangedScripts(force); }
			bool ReloadQueuedScripts() override { return BoltScriptHost::ReloadQueuedScripts(); }
			std::string RebuildErrors() override { return BoltScriptHost::RebuildErrors(); }

		private:
			static constexpr std::string_view k_TypePrefix = "bolt:";
		};
	}

	ScriptLanguageHost& GetLanguageHost() {
		static BoltLanguageHost host;
		return host;
	}
}
