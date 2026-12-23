		uint64_t EntityId(uint64_t, uint64_t) noexcept { return s_Frame ? s_Frame->Entity : 0; }
		uint64_t FirstUpdate(uint64_t, uint64_t) noexcept { return s_Frame && !s_Frame->Started; }
		uint64_t ReadState(uint64_t, uint64_t) noexcept { return s_Frame ? s_Frame->State : 0; }
		uint64_t WriteState(uint64_t, uint64_t value) noexcept {
			if (!s_Frame) return 0;
			s_Frame->State = value;
			return value;
		}
		uint64_t DeltaMicros(uint64_t, uint64_t) noexcept {
			if (!s_Frame) return 0;
			const double micros = NativeScriptHost::GetEngineAPI().GetDeltaTime() * 1000000.0;
			return std::isfinite(micros) ? static_cast<uint64_t>(std::round(std::clamp(micros, 0.0, double(UINT32_MAX)))) : 0;
		}
		uint64_t MoveRight(uint64_t id, uint64_t milliUnits) noexcept {
			if (!s_Frame || id != s_Frame->Entity || milliUnits > UINT32_MAX) return 0;
			const auto& api = NativeScriptHost::GetEngineAPI();
			float x, y;
			api.GetPosition(s_Frame->Entity, &x, &y);
			api.SetPosition(s_Frame->Entity, x + static_cast<float>(milliUnits) / 1000.0f, y);
			return 1;
		}
		uint64_t Translate(uint64_t dx, uint64_t dy) noexcept {
			if (!s_Frame) return 0;
			const auto& api = NativeScriptHost::GetEngineAPI();
			float x, y;
			api.GetPosition(s_Frame->Entity, &x, &y);
			api.SetPosition(s_Frame->Entity, x + static_cast<float>(static_cast<int64_t>(dx)) / 1000.0f,
				y + static_cast<float>(static_cast<int64_t>(dy)) / 1000.0f);
			return 1;
		}
		uint64_t GetKey(uint64_t code, uint64_t) noexcept {
#if FUNKE_WITH_RENDER
			return s_Frame && code <= UINT16_MAX && Input::GetKey(static_cast<KeyCode>(code));
#else
			return 0;
#endif
		}
		uint64_t LogValue(uint64_t, uint64_t value) noexcept {
			try { FNK_INFO_TAG("Bolt", "{}", value); }
			catch (...) { return 0; }
			return 1;
		}

		void* CurrentUpdateSlot(uint64_t anyEvent, uint64_t) noexcept {
            if (!s_Frame) return nullptr;
            if (anyEvent==2) return sizeof(void*)==8 && s_Frame->Pump.Slot ? &s_Frame->Pump : nullptr;
            return anyEvent || s_Frame->Callback==Event::Update ? s_Frame->UpdateSlot : nullptr;
		}
		uint64_t RememberUpdateSlot(uint64_t key, void* slot, void*) noexcept {
			if (s_Frame && s_Frame->EntityProgram && key == s_Frame->Attachment &&
				key < s_Frame->EntityProgram->UpdateSlots.size())
				s_Frame->EntityProgram->UpdateSlots[key] = slot;
			return 0;
		}

		uint64_t Attachment(uint64_t, uint64_t) noexcept { return s_Frame ? (s_Frame->SystemHandle ? s_Frame->SystemHandle : s_Frame->Attachment) : 0; }
		uint64_t Callback(uint64_t, uint64_t) noexcept { return s_Frame ? static_cast<uint64_t>(s_Frame->Callback) : 0; }
		uint64_t PersistentEntityId(uint64_t, uint64_t) noexcept {
			auto* scene = ScriptEngine::GetScene();
			return scene && s_Frame ? GetEntityScriptId(*scene, static_cast<EntityHandle>(s_Frame->Entity)) : 0;
		}

		uint64_t TouchValue(uint64_t index, uint64_t part) noexcept {
			if (!s_Frame || index > INT_MAX) return 0;
			const auto get = ScriptApi().Input_GetTouch;
			int64_t id{}; int phase{}; float xy[4]{};
			if (!get || !get(static_cast<int>(index), &id, &phase, xy)) return 0;
			switch (part) {
				case 0: return 1;
				case 1: return static_cast<uint64_t>(id);
				case 2: return static_cast<uint64_t>(phase);
				case 3: return Pack(xy[0], xy[1]);
				case 4: return Pack(xy[2], xy[3]);
				default: return 0;
			}
		}
		uint64_t ContactValue(uint64_t index, uint64_t) noexcept {
			if (!s_Frame) return 0;
			const auto& c = s_Frame->Collision;
			switch (index) {
				case 0: return c.Other;
				case 1: return c.A;
				case 2: return c.B;
				case 3: return Pack(c.X, c.Y);
				case 4: return Encode(c.Z);
				case 5: return Pack(c.NormalX, c.NormalY);
				case 6: return Encode(c.NormalZ);
				case 7: return Pack(c.RelativeVelocityX, c.RelativeVelocityY);
				case 8: return Encode(c.RelativeVelocityZ);
				default: return 0;
			}
		}
		uint64_t CreateUnnamedEntity(uint64_t, uint64_t) noexcept {
			return s_Frame ? ScriptApi().Entity_Create(nullptr) : 0;
		}
		uint64_t DestroyEntities(uint64_t address, uint64_t count) noexcept {
			if (!count || !s_Frame) return 1;
			if (!address || count > INT_MAX) return 0;
			try {
				const auto* ids = reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(address));
				// A synchronous destroy callback can release or modify the storage that supplied the span.
				const std::vector<uint64_t> snapshot(ids, ids + count);
				if (Application::IsMainThread()) {
					Scene* scene = GetCurrentExecutionScene();
					if (!scene) scene = ScriptEngine::GetScene();
					if (scene && scene->TryDestroyRuntimeEntityBatch(snapshot)) return 1;
				}
				const auto destroy = ScriptApi().Entity_Destroy;
				for (uint64_t id : snapshot) {
					if (id != 0) destroy(id);
				}
				return 1;
			} catch (...) { return 0; }
		}
        uint64_t TakeReloadState(uint64_t, uint64_t) noexcept {
            if (!s_Frame || !s_Frame->EntityProgram) return 0;
            auto saved = s_Frame->EntityProgram->ReloadStates.extract(s_Frame->Attachment);
            if (saved.empty()) return 0;
            s_Frame->Text = std::move(saved.mapped());
            return s_Frame->Text.size();
        }

		uint64_t TextByte(uint64_t byte, uint64_t reset) noexcept {
			if (!s_Frame) return 0;
			try {
				if (reset == 2) return byte < s_Frame->Text.size() ? static_cast<unsigned char>(s_Frame->Text[byte]) : 0;
				if (reset) s_Frame->Text.clear();
				else s_Frame->Text.push_back(static_cast<char>(byte));
			} catch (...) { return 0; }
			return 1;
		}
		ScriptComponent* ComponentStore(uint64_t id, bool create) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!ResolveEntityReference(id, scene, handle)) return nullptr;
			auto entity = scene->GetEntity(handle);
			if (create) return &entity.GetOrAddComponent<ScriptComponent>();
			return entity.HasComponent<ScriptComponent>() ? &entity.GetComponent<ScriptComponent>() : nullptr;
		}
		uint64_t CustomHas(uint64_t id, uint64_t guid) {
			auto* store = ComponentStore(id, false);
			return store && store->HasScript(std::to_string(guid), ScriptType::Bolt);
		}
		uint64_t CustomAdd(uint64_t id, uint64_t guid) {
			auto* store = ComponentStore(id, true);
			return store && store->AddScript(std::to_string(guid), ScriptType::Bolt);
		}
		uint64_t CustomRemove(uint64_t id, uint64_t guid) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!ResolveEntityReference(id, scene, handle) || !scene->HasComponent<ScriptComponent>(handle)) return 0;
			auto& scripts = scene->GetComponent<ScriptComponent>(handle).Scripts;
			const auto identity = std::to_string(guid);
			for (size_t i=0; i<scripts.size(); ++i)
				if (scripts[i].GetType()==ScriptType::Bolt && scripts[i].GetClassName()==identity)
					return ScriptSystem::RemoveScript(scene->GetEntity(handle), i);
			return 0;
		}
		uint64_t CustomRead(uint64_t id, uint64_t) {
			auto* store = ComponentStore(id, false);
			if (!s_Frame || !store) return 0;
			auto it = store->PendingFieldValues.find(s_Frame->Text);
			if (it == store->PendingFieldValues.end()) return 0;
			s_Frame->Text = it->second;
			return s_Frame->Text.size() + 1;
		}
		uint64_t CustomWrite(uint64_t id, uint64_t) {
			auto* store = ComponentStore(id, false);
			if (!s_Frame || !store) return 0;
			const auto& text = s_Frame->Text;
			auto split = text.find('=');
			auto dot = text.find('.');
			if (split == text.npos || dot >= split || !store->HasScript(text.substr(0, dot), ScriptType::Bolt)) return 0;
			store->PendingFieldValues[text.substr(0,split)] = text.substr(split+1);
			return 1;
		}

		ManagedFieldAccess s_ManagedFieldAccess = nullptr;
		template<auto Member> uint64_t ManagedMembership(uint64_t id, uint64_t) {
			if (!s_Frame) return 0;
			return (ScriptApi().*Member)(id, s_Frame->Text.c_str());
		}
		template<bool Write> uint64_t ManagedField(uint64_t id, uint64_t) {
			if (!s_Frame || !s_ManagedFieldAccess) return 0;
			const auto message = s_Frame->Text;
			const auto end = Write ? message.find('=') : message.size();
			if (end == message.npos) return 0;
			const auto split = message.rfind('.', end);
			if (split == message.npos || split >= end) return 0;
			const auto type = message.substr(0, split), field = message.substr(split + 1, end - split - 1);
			auto* result = s_ManagedFieldAccess(id, type.c_str(), field.c_str(), Write ? message.c_str() + end + 1 : nullptr);
			if (!result) return 0;
			if constexpr (Write) return 1;
			s_Frame->Text = result;
			return s_Frame->Text.size() + 1;
		}
        uint64_t ManagedTaskState(uint64_t id,uint64_t) {
            const char* value=s_ManagedFieldAccess?s_ManagedFieldAccess(id,"<Task>","state",nullptr):nullptr;
            return value && value[0]>='0' && value[0]<='3' ? value[0]-'0' : 3;
        }
        uint64_t ManagedTaskText(uint64_t id,uint64_t fault) {
            if(!s_Frame) return 0;
            const char* value=s_ManagedFieldAccess?s_ManagedFieldAccess(id,"<Task>",fault?"error":"result",nullptr):nullptr;
            s_Frame->Text=value?value:"Managed task is unavailable";
            return s_Frame->Text.size();
        }
        uint64_t ManagedToken(uint64_t handle,uint64_t release) {
            const char* value=s_ManagedFieldAccess?s_ManagedFieldAccess(handle,"<CancellationToken>",release?"release":"state",nullptr):nullptr;
            return !value || *value!='0';
        }
        uint64_t ManagedTaskRelease(uint64_t id,uint64_t) {
            if(s_ManagedFieldAccess) s_ManagedFieldAccess(id,"<Task>","release",nullptr);
            return 0;
        }
		struct System;
		struct SystemProgram : Program {
			std::deque<std::tuple<std::shared_ptr<System>, Event, Scene*, EventData>> Pending;
			bool Running = false;
			~SystemProgram() {
				ReleaseConsoleCommands(this);
				SceneLoads::ReleaseGeneration(&Path);
				AssetLoads::ReleaseGeneration(&Path);
				RuntimeTextures::ReleaseGeneration(&Path);
				if (Compiler) s_API.Destroy(Compiler);
			}
		};
		std::unordered_map<std::string, std::weak_ptr<SystemProgram>> s_SystemPrograms;
		struct System {
			std::string Identity;
			Scene* Owner = nullptr;
			std::shared_ptr<SystemProgram> Module;
			std::unordered_map<std::string,std::string> Overrides;
			bool Awake = false, Enabled = false, Started = false;
			bool Global = false;
			uint32_t Handle = 0;
		};
		std::map<uint32_t, std::shared_ptr<System>> s_Systems;
		uint32_t s_NextSystem = 0x80000000u;
		thread_local System* s_CurrentSystem = nullptr;

		struct CoroutineOwner {
			Scene* Owner;
			uint32_t Entity;
			std::string Identity;
			uint32_t SystemHandle;
			Program* Module = nullptr;
            uint64_t Attachment = 0;
            auto operator<=>(const CoroutineOwner& rhs) const {
                return std::tie(Owner,Entity,Identity,SystemHandle)<=>std::tie(rhs.Owner,rhs.Entity,rhs.Identity,rhs.SystemHandle);
            }
		};
		class CoroutineOwners {
            std::set<CoroutineOwner> members;
            std::shared_ptr<const std::vector<CoroutineOwner>> snapshot;
        public:
            bool empty() const { return members.empty(); }
            bool contains(const CoroutineOwner& key) const { return members.contains(key); }
            void insert(const CoroutineOwner& key) { if (members.insert(key).second) snapshot.reset(); }
            void erase(const CoroutineOwner& key) { if (members.erase(key)) snapshot.reset(); }
            template<class F> void EraseIf(F match) { if (std::erase_if(members,match)) snapshot.reset(); }
            auto Snapshot() {
                if (!snapshot) snapshot=std::make_shared<std::vector<CoroutineOwner>>(members.begin(),members.end());
                return snapshot;
            }
            bool Current(const std::shared_ptr<const std::vector<CoroutineOwner>>& value) const { return value==snapshot; }
        };
        CoroutineOwners s_Coroutines;
		uint64_t s_Epoch = 0;
		float s_CoroutineDelta = 0;
		uint64_t CoroutineClock(uint64_t delta, uint64_t) {
			return delta ? Encode(s_CoroutineDelta) : s_Epoch;
		}
		uint64_t ScheduleCoroutine(uint64_t active, uint64_t) {
			if (!s_Frame) return 0;
            if (active==2 || active==3) {
                s_Frame->Pump.Watched=active==2;
                if (s_Frame->EntityProgram && s_Frame->Attachment<s_Frame->EntityProgram->WatchedSlots.size())
                    s_Frame->EntityProgram->WatchedSlots[s_Frame->Attachment]=active==2;
                if (active==3) return 0;
                active=1;
            }
            if (s_Frame->Callback == Event::Destroy || s_Frame->Callback==Event::CancelCoroutines || s_Frame->Callback==Event::ReleaseSystemState) return 0;
			if (active && (s_Frame->Callback==Event::PumpUpdate || s_Frame->Callback==Event::PumpFixed) && s_Frame->PumpingActive) return 0;
            const bool system = s_CurrentSystem && !s_Frame->Attachment && s_CurrentSystem->Identity == s_Frame->Identity;
			CoroutineOwner key{system ? nullptr : ScriptEngine::GetScene(), s_Frame->Entity, s_Frame->Identity, system ? s_CurrentSystem->Handle : 0,s_Frame->EntityProgram,s_Frame->Attachment};
			if (active) s_Coroutines.insert(key); else s_Coroutines.erase(key);
            s_Frame->PumpingActive=active!=0;
            s_Frame->Pump.Scheduled=active!=0;
			return 0;
		}
		Scene* QueryScene(std::string_view name) {
			auto* current = ScriptEngine::GetScene();
			if (current && current->GetName() == name) return current;
			return SceneManager::GetLoadedScene(std::string(name)).lock().get();
		}
		uint64_t SceneInfo(uint64_t, uint64_t count) {
			auto* scene = s_Frame ? QueryScene(s_Frame->Text) : nullptr;
			if (!scene) return 0;
			if (!count) return scene->IsLoaded();
			return scene->IsLoaded() ? scene->GetEntityCount() : 0;
		}
		struct QueryRequirement { uint64_t Id; bool Custom; std::string SerializedName; };
		std::vector<QueryRequirement> QueryRequirements(std::string_view text) {
			std::vector<QueryRequirement> result;
			while (!text.empty()) {
				auto end = text.find('|');
				auto key = text.substr(0,end);
				if (key.starts_with("@")) {
					result.push_back({0, false, "type:" + std::string(key.substr(1))});
				} else if (key.starts_with("bolt:") || key.starts_with("type:")) {
					result.push_back({0, false, std::string(key)});
				} else if (!key.empty()) {
					const bool custom=key.front()=='#';
					if (custom) key.remove_prefix(1);
					uint64_t id=UINT64_MAX;
					auto parsed=std::from_chars(key.data(),key.data()+key.size(),id);
					result.push_back({parsed.ec==std::errc{} && parsed.ptr==key.data()+key.size() ? id : UINT64_MAX,custom});
				}
				if (end==text.npos) break;
				text.remove_prefix(end+1);
			}
			return result;
		}
		uint64_t SceneQuery(uint64_t, uint64_t filter) {
			if (!s_Frame) return 0;
			auto& ids=s_Frame->QueryResults;
			ids.clear();
			std::string_view text=s_Frame->Text;
			const auto first = text.find('\n');
			if (first == text.npos) return 0;
			const auto second = text.find('\n', first + 1);
			if (second == text.npos) return 0;
			auto* scene=QueryScene(text.substr(0,first));
			if (!scene) return 0;
			const auto required=QueryRequirements(text.substr(first+1,second-first-1));
			const auto excluded=QueryRequirements(text.substr(second+1));
			for (auto h: scene->GetRegistry().view<entt::entity>()) {
				const auto id=GetEntityScriptId(*scene,h);
				if (!id) continue;
				if (filter && (ScriptApi().Entity_GetIsEnabledInHierarchy(id)!=0)!=(filter==1)) continue;
				auto has=[id](const QueryRequirement& key) {
					if (!key.SerializedName.empty()) return ScriptApi().Entity_HasComponent(id, key.SerializedName.c_str()) != 0;
					return key.Custom ? CustomHas(id,key.Id)!=0 : ComponentCall<&NativeBindings::Entity_HasComponent>(id,key.Id)!=0;
				};
				if (std::all_of(required.begin(),required.end(),has) && std::none_of(excluded.begin(),excluded.end(),has)) ids.push_back(id);
			}
			return ids.size();
		}
		uint64_t QueryResult(uint64_t index, uint64_t) {
			return s_Frame && index<s_Frame->QueryResults.size() ? s_Frame->QueryResults[index] : 0;
		}
		uint64_t ToggleSceneSystem(uint64_t, uint64_t mode) {
			if (!s_Frame) return 0;
			const auto split = s_Frame->Text.find('\n');
			if (split == std::string::npos) return 0;
			const auto name = s_Frame->Text.substr(0, split), identity = s_Frame->Text.substr(split + 1);
			auto* scene = QueryScene(name);
			if (!scene) return 0;
			return mode ? scene->SetSceneSystemEnabled(identity, mode == 1) : scene->IsSceneSystemEnabled(identity);
		}
		uint64_t ToggleGlobalSystem(uint64_t, uint64_t enabled) {
			if (s_Frame) {
				const std::string identity = s_Frame->Text;
				ScriptEngine::SetGlobalSystemEnabled(identity, enabled != 0);
			}
			return 0;
		}
		uint64_t SystemSceneName(uint64_t, uint64_t) {
			if (!s_Frame || !s_CurrentSystem || !s_CurrentSystem->Owner) return 0;
			s_Frame->Text = s_CurrentSystem->Owner->GetName();
			return s_Frame->Text.size();
		}
		uint64_t SystemEnabled(uint64_t write, uint64_t value) {
			if (!s_CurrentSystem || !s_CurrentSystem->Owner) return 0;
			auto& scene = *s_CurrentSystem->Owner;
			if (write) scene.SetSceneSystemEnabled(s_CurrentSystem->Identity, value != 0);
			return scene.IsSceneSystemEnabled(s_CurrentSystem->Identity);
		}
		struct Inspection {
			const std::string* Filter;
			std::vector<Field>* Snapshot;
		};
		thread_local Inspection s_Inspection{};
		uint64_t FieldRead(uint64_t index, uint64_t) noexcept {
			if (!s_Frame || index >= s_Frame->Fields.size()) return 0;
			try {
				const auto& name = s_Frame->Fields[index].Name;
				if (s_Inspection.Filter && name != *s_Inspection.Filter) return 0;
				if (s_CurrentSystem && s_Frame->Attachment == 0 && s_Frame->Identity == s_CurrentSystem->Identity) {
					auto it = s_CurrentSystem->Overrides.find(name);
					if (it == s_CurrentSystem->Overrides.end()) return 0;
					s_Frame->Text = it->second;
					return s_Frame->Text.size() + 1;
				}
				auto* scene = ScriptEngine::GetScene();
				auto entity = static_cast<EntityHandle>(s_Frame->Entity);
				if (!scene || !scene->IsValid(entity) || !scene->HasComponent<ScriptComponent>(entity)) return 0;
				const auto& values = scene->GetComponent<ScriptComponent>(entity).PendingFieldValues;
				auto value = values.find(s_Frame->Identity + "." + name);
				if (value == values.end()) return 0;
				s_Frame->Text = value->second;
				return s_Frame->Text.size() + 1;
			} catch (...) { return 0; }
		}
		uint64_t FieldWrite(uint64_t index, uint64_t) noexcept {
			auto* fields = s_Inspection.Snapshot;
			if (!s_Frame || !fields || index >= fields->size()) return 0;
			try { (*fields)[index].Value = s_Frame->Text; } catch (...) { return 0; }
			return 1;
		}
