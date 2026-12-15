	uint32_t CreateSystem(const std::string& identity, Scene* owner, bool global) {
		if (!IsSystemAsset(identity, global) || (!global && !owner)) return 0;
		auto system = std::make_shared<System>();
		system->Owner = owner;
		system->Global = global;
		system->Identity = identity;
		auto& cached = s_SystemPrograms[identity];
		system->Module = cached.lock();
		if (!system->Module) {
			system->Module = std::make_shared<SystemProgram>();
			Refresh(identity, *system->Module, true, global ? ScriptBase::Global : ScriptBase::Scene);
			if (!system->Module->Active) return 0;
			cached = system->Module;
		}
		while (s_Systems.contains(s_NextSystem)) s_NextSystem = 0x80000000u | (s_NextSystem + 1);
		const auto handle = s_NextSystem;
		s_NextSystem = 0x80000000u | (s_NextSystem + 1);
		system->Handle = handle;
		s_Systems.emplace(handle, std::move(system));
		return handle;
	}

	static void InvokeEntity(PendingCall& call);
	static void DrainPendingEntities();

	void InvokeSystem(uint32_t handle, Event event, Scene* source, const EventData& data) {
		auto found = s_Systems.find(handle);
		if (found == s_Systems.end()) return;
		auto program = found->second->Module;
		program->Pending.emplace_back(found->second, event, source, data);
		if (program->Running) return;
		program->Running = true;
		auto& module = *program;
		while (!program->Pending.empty()) {
			auto [system, next, eventScene, notification] = std::move(program->Pending.front());
			program->Pending.pop_front();
			Scene* owner = eventScene ? eventScene : (system->Global ? SceneManager::GetActiveScene() : system->Owner);
			std::optional<SceneExecutionScope> scope;
			if (owner) scope.emplace(*owner);
			auto previousScene = ScriptEngine::GetScene();
			ScriptEngine::SetScene(owner);
			if (next == Event::Awake) system->Awake = true;
			if (next == Event::Enable || next == Event::Disable) system->Enabled = next == Event::Enable;
			if (next == Event::Start) system->Started = true;
			Frame frame{0, true, 0, next, 0, {}, {}, module.Path, system->Identity, module.Fields};
			frame.SystemHandle = system->Handle;
            frame.Notification = std::move(notification);
			auto previousFrame = std::exchange(s_Frame, &frame);
			auto previousSystem = std::exchange(s_CurrentSystem, system.get());
			char diagnostic[2048]{};
			int32_t code = 0;
			const int status = RunProgram(module, true, code, diagnostic, sizeof(diagnostic));
			s_CurrentSystem = previousSystem;
			s_Frame = previousFrame;
			if ((status != BOLT_HOST_OK || code != 0) && !module.ReportedRunError) {
				module.ReportedRunError = true;
				FNK_ERROR_TAG("Bolt", "System '{}' returned {}: {}", module.Path, code, diagnostic);
			}
			ScriptEngine::SetScene(previousScene);
		}
		program->Running = false;
		if (!s_Frame) DrainPendingEntities();
	}

#include "Scripting/Bolt/EditorWindows.inl"

	void ReleaseSystem(uint32_t handle) {
		InvokeSystem(handle, Event::ReleaseSystemState);
		s_Coroutines.EraseIf([handle](const auto& key) { return key.SystemHandle == handle; });
		s_Systems.erase(handle);
		std::erase_if(s_SystemPrograms, [](const auto& item) { return item.second.expired(); });
	}

	void PumpCoroutines(bool fixed, float deltaTime) {
		if (s_Coroutines.empty()) return;
		++s_Epoch;
		s_CoroutineDelta = deltaTime;
		const auto owners = s_Coroutines.Snapshot();
		const auto event = fixed ? Event::PumpFixed : Event::PumpUpdate;
		for (size_t index=0;index<owners->size();++index) {
            const auto& key=(*owners)[index];
            if (!s_Coroutines.Current(owners) && !s_Coroutines.contains(key)) continue;
			if (key.SystemHandle) { InvokeSystem(key.SystemHandle, event); continue; }
			const auto entity = static_cast<EntityHandle>(key.Entity);
			auto* scripts=key.Owner ? key.Owner->GetRegistry().try_get<ScriptComponent>(entity) : nullptr;
            if (!scripts || !scripts->HasScript(key.Identity,ScriptType::Bolt)) {
                s_Coroutines.erase(key);
                continue;
            }
            SceneExecutionScope scope(*key.Owner);
            auto previous=ScriptEngine::GetScene();
            ScriptEngine::SetScene(key.Owner);
            if (key.Module && key.Module->Active && s_Coroutines.Current(owners) && !s_Frame) {
                auto& program=*key.Module;
                PendingCall call{key.Owner,key.Identity,program,
                    {key.Entity,false,0,event,key.Attachment,{}, {},program.Path,key.Identity,program.Fields}};
                const bool batch=s_API.RunBatch && program.Jobs && program.Jobs->Image &&
                    index+1<owners->size() && (*owners)[index+1].Module==&program;
                if (!batch) {
                    InvokeEntity(call);
                } else {
                    struct Cursor {
                        const std::shared_ptr<const std::vector<CoroutineOwner>>& Owners;
                        size_t Index;
                        Frame& Context;
                        Program& Module;
                        Scene* ScenePtr;
                        void Bind(const CoroutineOwner& owner) {
                            Context.QueryBorrows.CloseAll();
                            Context.Entity=owner.Entity;
                            Context.Attachment=owner.Attachment;
                            Context.EntityProgram=&Module;
                            Context.UpdateSlot=Module.UpdateSlots[owner.Attachment];
                            Context.PumpingActive=true;
                            Context.Pump={Context.UpdateSlot,s_Epoch,s_CoroutineDelta,static_cast<uint32_t>(Context.Callback),Module.WatchedSlots[owner.Attachment],1};
                        }
                        static int Advance(void* data) {
                            auto& c=*static_cast<Cursor*>(data);
                            if (c.Context.State || !s_Pending.empty() || !s_Coroutines.Current(c.Owners) || c.Index+1>=c.Owners->size()) return 0;
                            const auto& next=(*c.Owners)[c.Index+1];
                            if (next.Module!=&c.Module || next.Owner!=c.ScenePtr || next.SystemHandle) return 0;
                            const auto entity=static_cast<EntityHandle>(next.Entity);
                            auto* scripts=c.ScenePtr->GetRegistry().try_get<ScriptComponent>(entity);
                            if (!scripts || !scripts->HasScript(next.Identity,ScriptType::Bolt)) return 0;
                            ++c.Index;
                            c.Context.Text.clear();
                            c.Context.QueryResults.clear();
                            c.Bind(next);
                            return 1;
                        }
                    };
                    auto& frame=call.Context;
                    Cursor cursor{owners,index,frame,program,key.Owner};
                    cursor.Bind(key);
                    s_Frame=&frame;
                    char diagnostic[2048]{};
                    int32_t code=0;
                    const int status=s_API.RunBatch(program.Jobs->Image,Cursor::Advance,&cursor,&code,diagnostic,sizeof(diagnostic));
                    s_Frame=nullptr;
                    index=cursor.Index;
                    if (status!=BOLT_HOST_OK || code) {
                        if (!program.ReportedRunError) FNK_ERROR_TAG("Bolt","{} on entity {} returned {}: {}",program.Path,frame.Entity,code,diagnostic);
                        program.ReportedRunError=true;
                    } else if (frame.State) {
                        if (auto* store=key.Owner->GetRegistry().try_get<ScriptComponent>(static_cast<EntityHandle>(frame.Entity)))
                            for (auto& live:store->Scripts) if (live.GetType()==ScriptType::Bolt && live.GetClassName()==key.Identity) {
                                live.SetBoltState(frame.State);
                                break;
                            }
                    }
                }
                if (!s_Pending.empty()) DrainPendingEntities();
            } else {
                ScriptInstance instance(key.Identity,ScriptType::Bolt);
                Dispatch(instance,entity,event);
            }
            ScriptEngine::SetScene(previous);
		}
	}

    namespace {
        void CancelProgramCoroutines(Program& program) {
            const auto owners=s_Coroutines.Snapshot();
            for (const auto& owner:*owners) {
                if(!s_Coroutines.contains(owner)) continue;
                if(owner.SystemHandle) {
                    auto it=s_Systems.find(owner.SystemHandle);
                    if(it==s_Systems.end() || it->second->Module.get()!=&program)continue;
                    InvokeSystem(owner.SystemHandle,Event::CancelCoroutines);
                } else {
                    auto it=s_Programs.find(owner.Identity);
                    if(it==s_Programs.end() || &it->second!=&program)continue;
                    const auto entity=static_cast<EntityHandle>(owner.Entity);
                    if(owner.Owner && owner.Owner->IsValid(entity)) {
                        SceneExecutionScope scope(*owner.Owner);
                        auto* previous=ScriptEngine::GetScene();
                        ScriptEngine::SetScene(owner.Owner);
                        ScriptInstance instance(owner.Identity,ScriptType::Bolt);
                        Dispatch(instance,entity,Event::CancelCoroutines);
                        ScriptEngine::SetScene(previous);
                    }
                }
                s_Coroutines.erase(owner);
            }
        }
    }

    void RegisterNativeStructs() {
        if (!Application::IsMainThread()) return;
        const auto* app = Application::GetInstance();
        if (!app || !app->GetSceneManager()) return;
        if (!EngineModules::IsActive(EngineModule::Bolt)) return;
        static uint64_t lastAssets=UINT64_MAX, lastRegistry=UINT64_MAX;
        auto& registry=SceneManager::GetComponentRegistry();
        const auto version=AssetRegistry::GetChangeVersion();
        if(lastAssets==version && lastRegistry==registry.GetGeneration())return;
#ifdef FUNKE_BOLT_AOT
        std::string error;
        if (!InstallAotLayouts(error)) { FNK_ERROR_TAG("Bolt", "{}", error); return; }
#else
#ifdef FNK_PLATFORM_WINDOWS
        if (IsWindowsAotPlayer()) {
            std::string error;
            if (!InstallWindowsLayouts(error)) { FNK_ERROR_TAG("Bolt", "{}", error); return; }
        } else
#endif
        {
            const auto units = ComponentUnits();
            auto first = std::find_if(units.begin(), units.end(), [](const auto& unit) {
                return !unit.Managed && unit.Kind == ScriptBase::NativeStruct;
            });
            if (first != units.end()) {
                std::string diagnostic;
                BoltCompiler* compiler = nullptr;
                bool entity = false;
                std::vector<Field> unused;
                if (!s_API.Open(diagnostic) || !Compile(s_API, compiler, first->Path, entity, unused, diagnostic, &units, nullptr, true))
                    FNK_ERROR_TAG("Bolt", "Cannot register ECS structs: {}", diagnostic);
                if (compiler) s_API.Destroy(compiler);
            }
        }
#endif
        lastAssets=version;lastRegistry=registry.GetGeneration();
    }

	void BroadcastApplicationEvent(Event event, Scene* source, const EventData& data) {
        const bool sceneLoad = event >= Event::SceneLoadSucceeded && event <= Event::PumpSceneLoads;
		for (auto& [identity, program] : s_Programs) {
			if (!program.Active || !program.EntityScript || (event == Event::UiDispatch && !program.UiEvents) || (sceneLoad && !program.SceneLoads)) continue;
			s_Pending.push_back({nullptr, identity, program,
				{0, true, 0, event, 0, {}, {}, program.Path, identity, program.Fields}, source});
            s_Pending.back().Context.Notification = data;
		}
		// Runs several times per frame; without Bolt systems it must not allocate.
		if (!s_Systems.empty()) {
			std::unordered_set<SystemProgram*> modules;
			std::vector<uint32_t> handles;
			for (const auto& [handle, system] : s_Systems) {
				if (sceneLoad && !system->Module->SceneLoads) continue;
				if (event == Event::UiDispatch && (!system->Module->UiEvents || (!system->Global && system->Owner != source))) continue;
				if (modules.insert(system->Module.get()).second) handles.push_back(handle);
			}
			for (const auto handle : handles) InvokeSystem(handle, event, source, data);
		}
		if (!s_Frame) DrainPendingEntities();
		if (event == Event::NotifyPlayModeExited) {
            s_PlayResetActive = false;
            RuntimeTextures::ExitPlay();
        }
	}

    bool ResetRegisteredPlayState() {
        s_PlayResetActive = true;
        ++s_PlayResetEpoch;
        std::vector<std::string> candidates;
        for (const auto& [identity, program] : s_Programs)
            if (program.Active && program.HasPlayReset) candidates.push_back(identity);
        for (const auto& asset : AssetRegistry::GetAssetsByKind(AssetKind::Script)) {
            const auto identity = std::to_string(asset.Id);
            if (s_Programs.contains(identity) || !ScriptTypeEqualsIgnoreCase(Path::FromUtf8(asset.Path).extension().string(), ".bolt")) continue;
            auto source = File::ReadAllText(asset.Path);
            if (source.find("ResetOnPlay") == std::string::npos) continue;
            ScriptBase kind;
            ScriptClass(source, kind);
            if (kind != ScriptBase::Procedural && kind != ScriptBase::Entity) continue;
            std::vector<std::pair<std::string, std::string>> calls;
            try { BindPlayResetMethods(source, asset.Path, calls); }
            catch (const std::exception& error) { FNK_ERROR_TAG("Bolt", "{}: {}", asset.Path, error.what()); return false; }
            if (!calls.empty()) candidates.push_back(identity);
        }
        std::sort(candidates.begin(), candidates.end());
        for (const auto& identity : candidates) {
            auto [entry, inserted] = s_Programs.try_emplace(identity);
            auto& program = entry->second;
            if (inserted) Refresh(identity, program, true);
            if (!program.Active || !ResetModulePlayState(identity, program)) return false;
        }
        std::vector<std::pair<std::string, std::shared_ptr<SystemProgram>>> systems;
        for (const auto& [identity, weak] : s_SystemPrograms)
            if (auto program = weak.lock(); program && program->Active && program->HasPlayReset)
                systems.emplace_back(identity, std::move(program));
        std::sort(systems.begin(), systems.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& [identity, program] : systems)
            if (!ResetModulePlayState(identity, *program)) return false;
        return true;
    }

	void BroadcastSystems(Event event) {
		std::vector<uint32_t> handles;
		for (const auto& [handle, system] : s_Systems) handles.push_back(handle);
		for (const auto handle : handles) InvokeSystem(handle, event);
	}

	void SetSystemField(uint32_t handle, const char* name, const char* value) {
		auto found = s_Systems.find(handle);
		if (found == s_Systems.end() || !name || !value) return;
		found->second->Overrides[name] = value;
		auto previous = s_Inspection;
		std::string filter(name);
		s_Inspection = {&filter, nullptr};
		InvokeSystem(handle, Event::ApplyField);
		s_Inspection = previous;
	}
