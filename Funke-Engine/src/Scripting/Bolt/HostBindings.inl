		uint64_t LogText(uint64_t level, uint64_t line) noexcept {
			if (!s_Frame || level > 3) return 0;
			const auto& api = ScriptApi();
			const auto fn = level == 0 ? api.Log_Trace : level == 1 ? api.Log_Info : level == 2 ? api.Log_Warn : api.Log_Error;
			fn(s_Frame->Text.c_str(), s_Frame->LogFile.empty() ? s_Frame->Path.c_str() : s_Frame->LogFile.c_str(), static_cast<int>(line));
            if (s_Frame->Callback != Event::LogMessage) {
                try { BroadcastApplicationEvent(Event::LogMessage, nullptr, {0, s_Frame->Text}); } catch (...) {}
            }
			return 1;
		}
        thread_local uint64_t s_QueryPartition=0;
        uint64_t RunJobRanges(uint64_t parts,void* entry,void* data) noexcept {
            if (!parts || parts>INT_MAX || !entry || !data) return 0;
            auto run=reinterpret_cast<int32_t (*)(void*)>(entry);
            std::atomic<bool> completed{true};
            try {
                auto execute=[&](size_t i) {
                    const auto previous=std::exchange(s_QueryPartition,i);
                    if (!run(data)) completed.store(false,std::memory_order_relaxed);
                    s_QueryPartition=previous;
                };
                if (parts==1) execute(0);
                else ParallelFor(0,static_cast<size_t>(parts),execute,1);
                return completed.load(std::memory_order_relaxed);
            } catch (...) { return 0; }
        }
        struct JobView { std::vector<void*> Cells; int Rows = 0; void* Dense = nullptr; };
        std::mutex s_JobViewMutex;
        std::map<uint64_t,JobView> s_JobViews;
        std::vector<void*> s_FreeJobCells;
        struct QuerySpec {
            std::array<std::string,5> Names;
            uint64_t Generation = 0, Token = 0;
        };
        std::array<QuerySpec,256> s_QueryPlans{};
        uint64_t s_NextQueryPlan=1;
        uint64_t RememberQueryPlan(uint64_t, uint64_t) {
            if (!s_Frame) return 0;
            QuerySpec spec{{},SceneManager::GetComponentRegistry().GetGeneration()};
            std::string_view rest=s_Frame->Text;
            for (size_t i=0;i<4;i++) {
                auto split=rest.find('\n');
                if (split==rest.npos) return 0;
                spec.Names[i]=rest.substr(0,split);
                rest.remove_prefix(split+1);
            }
            spec.Names[4]=rest;
            const auto token=s_NextQueryPlan++;
            spec.Token=token;
            s_QueryPlans[token%s_QueryPlans.size()]=std::move(spec);
            return token;
        }
        uint64_t OpenJobView(uint64_t enable, uint64_t plan) noexcept {
            if (!s_Frame || enable>2) return 0;
            uint64_t borrow=0;
            try {
                if (!plan) plan=RememberQueryPlan(0,0);
                if (!plan) return 0;
                const auto& spec=s_QueryPlans[plan%s_QueryPlans.size()];
                if (spec.Token!=plan || spec.Generation!=SceneManager::GetComponentRegistry().GetGeneration()) return UINT64_MAX;
                const auto& [scene,writes,reads,required,excluded]=spec.Names;
                auto columns=[](const std::string& names)->size_t{return names.empty()?0:1+std::count(names.begin(),names.end(),'|');};
                size_t stride=columns(writes)+columns(reads);
                if(!stride) return 0;
                const auto& api=ScriptApi();
                borrow=api.Scene_BeginJobQueryBorrow(scene.c_str(),writes.c_str(),reads.c_str());
                if(!borrow) return 0;
                JobView view{};
                const auto& column=writes.empty()?reads:writes;
                if (stride==1 && excluded.empty() && (required.empty() || required==column)) {
                    auto owner=SceneManager::GetLoadedScene(scene).lock();
                    const auto* info=SceneManager::GetComponentRegistry().FindBySerializedName(column);
                    if (owner && owner->IsLoaded() && info && info->IsModuleActive() && info->dynamicStorage) {
                        auto& registry=owner->GetRegistry();
                        const auto* disabled=registry.storage(entt::type_hash<DisabledTag>::value());
                        if (!enable || !disabled || disabled->empty()) {
                            auto pool=info->dynamicStorage->GetSceneView(registry);
                            if (pool.Size()>INT_MAX) throw std::length_error("ECS job view too large");
                            if (enable!=2 && pool.Size()) {
                                view.Rows=static_cast<int>(pool.Size());
                                view.Dense=pool.Get(pool.Entities().front());
                            }
                            std::lock_guard lock(s_JobViewMutex);
                            s_JobViews.emplace(borrow,std::move(view));
                            return borrow;
                        }
                    }
                }
                { std::lock_guard lock(s_JobViewMutex); view.Cells.swap(s_FreeJobCells); }
                int capacity=static_cast<int>(std::min<size_t>(INT_MAX,view.Cells.size()/stride));
                for(;;) {
                    view.Rows=api.Scene_OpenQueryView(scene.c_str(),writes.c_str(),reads.c_str(),required.c_str(),excluded.c_str(),static_cast<int>(enable),view.Cells.data(),capacity);
                    if(view.Rows<0) throw std::runtime_error("ECS job view failed");
                    if(view.Rows<=capacity) break;
                    capacity=view.Rows;
                    if(static_cast<size_t>(capacity)>view.Cells.max_size()/stride) throw std::length_error("ECS job view too large");
                    view.Cells.resize(stride*capacity);
                }
                std::lock_guard lock(s_JobViewMutex);
                s_JobViews.emplace(borrow,std::move(view));
                return borrow;
            } catch(...) { if(borrow) ScriptApi().Scene_EndJobQueryBorrow(borrow); return 0; }
        }
        void* JobRows(uint64_t borrow,uint64_t dense) {
            std::lock_guard lock(s_JobViewMutex);
            const auto view=s_JobViews.find(borrow);
            return view==s_JobViews.end()?nullptr:(dense?view->second.Dense:view->second.Cells.data());
        }
        uint64_t JobRowCount(uint64_t borrow,uint64_t) {
            std::lock_guard lock(s_JobViewMutex);
            const auto view=s_JobViews.find(borrow);
            return view==s_JobViews.end()?0:view->second.Rows;
        }
        uint64_t CloseJobView(uint64_t borrow,uint64_t) {
            {
                std::lock_guard lock(s_JobViewMutex);
                auto view=s_JobViews.find(borrow);
                if (view==s_JobViews.end()) return 0;
                if (s_FreeJobCells.size()<view->second.Cells.size()) s_FreeJobCells.swap(view->second.Cells);
                s_JobViews.erase(view);
            }
            ScriptApi().Scene_EndJobQueryBorrow(borrow);
            return 1;
        }
        struct LayoutKey {
            std::string BoltName, ManagedName;
            uint64_t Size;
            uint64_t Generation = 0;
            const ComponentInfo* Info = nullptr;
        };
        std::vector<LayoutKey> s_LayoutKeys;
        void* NativeStructAddress(uint64_t entity, uint64_t request) {
            const auto token=request >> 1;
            const bool readOnly=(request & 1)!=0;
            if (s_Frame && token && token<=s_LayoutKeys.size()) {
                auto& layout=s_LayoutKeys[token-1];
                const auto& registry=SceneManager::GetComponentRegistry();
                if (layout.Generation != registry.GetGeneration()) {
                    layout.Info = NativeLayout(layout.BoltName, layout.Size);
                    if (!layout.Info) layout.Info = NativeLayout(layout.ManagedName, layout.Size);
                    layout.Generation=registry.GetGeneration();
                }
                const auto* info=layout.Info;
                if (!info || !info->IsModuleActive() || !info->getRaw) return nullptr;
                if (!info->isDynamic) {
                    const auto& name=info->serializedName;
                    return readOnly ? ScriptApi().Entity_GetComponentPtrReadOnly(entity,name.c_str()) : ScriptApi().Entity_GetComponentPtr(entity,name.c_str());
                }
                Scene* scene=nullptr;
                EntityHandle handle=entt::null;
                if (!ResolveEntityReference(entity,scene,handle)) return nullptr;
                return info->getRaw(scene->GetEntity(handle));
            }
            if (token) return nullptr;
            if (!s_Frame) return nullptr;
            const auto name=s_Frame->Text.c_str();
            return readOnly ? ScriptApi().Entity_GetComponentPtrReadOnly(entity,name) : ScriptApi().Entity_GetComponentPtr(entity,name);
        }
        // A synchronous visitor holds a normal scene borrow through its last row.
        // Only a complete, tightly packed dynamic column can bypass the filtered pointer view.
        uint64_t DenseQueryColumn(uint64_t token, uint64_t arguments) noexcept {
            if (!s_Frame || !arguments) return 0;
            const auto* sceneName = s_Frame->QueryBorrows.SceneName(token);
            if (!sceneName || sceneName->empty()) return 0;
            try {
                auto scene = SceneManager::GetLoadedScene(*sceneName).lock();
                if (!scene || !scene->IsLoaded()) return 0;
                struct Column { uint64_t Filter, Stride, Count; void* First; };
                auto& column = *reinterpret_cast<Column*>(arguments);
                const auto filter = column.Filter;
                const auto& key = s_Frame->Text;
                if (filter > 2 || key.empty() || key.find('|') != key.size() - 1) return 0;
                const auto* info = SceneManager::GetComponentRegistry().FindBySerializedName(key.substr(0, key.size() - 1));
                if (!info || !info->IsModuleActive() || !info->dynamicStorage || info->dynamicStorage->ElementSize() != column.Stride) return 0;
                auto& registry = scene->GetRegistry();
                const auto* disabled = registry.storage(entt::type_hash<DisabledTag>::value());
                if (filter && disabled && !disabled->empty()) return 0;
                const auto view = info->dynamicStorage->GetSceneView(registry);
                if (view.Size() > INT_MAX) return 0;
                const size_t count = filter == 2 ? 0 : view.Size();
                column.Count = count;
                column.First = count ? view.Get(view.Entities().front()) : nullptr;
                return 1;
            } catch (...) { return 0; }
        }
        uint64_t NativeStructId(uint64_t size, uint64_t cache) {
            if (!s_Frame) return 0;
            if (cache) {
                const auto bolt=cache == 2 ? s_Frame->Text : "bolt:"+s_Frame->Text;
                for (size_t i=0;i<s_LayoutKeys.size();++i)
                    if (s_LayoutKeys[i].Size==size && s_LayoutKeys[i].BoltName==bolt) return i+1;
                s_LayoutKeys.push_back({bolt,cache == 2 ? s_Frame->Text : "type:"+s_Frame->Text,size});
                return s_LayoutKeys.size();
            }
            const auto name=s_Frame->Text.c_str();
            return NativeLayout(name, size) ? ScriptApi().Component_GetTypeId(name) : 0;
        }
        using ScriptPreferences::DataPathSegment;
        using ScriptPreferences::GameDataDirectory;
        uint64_t ApplicationDataDirectory(uint64_t temporary, uint64_t) noexcept {
            if (!s_Frame) return 0;
            try {
                const auto directory = GameDataDirectory(temporary != 0);
                if (directory.empty()) return 0;
                std::filesystem::create_directories(directory);
                s_Frame->Text = Path::ToUtf8(directory);
                return s_Frame->Text.size();
            } catch (const std::exception& error) {
                FNK_CORE_ERROR_TAG("Bolt", "Could not open game data directory: {}", error.what());
                return 0;
            }
        }
        uint64_t SaveFile(uint64_t op, uint64_t keyBytes) noexcept {
            if (!s_Frame || keyBytes > s_Frame->Text.size()) return uint64_t(-2);
            try {
                const auto input = s_Frame->Text;
                if (!ApplicationDataDirectory(0, 0)) return uint64_t(-3);
                const auto folder = Path::FromUtf8(s_Frame->Text) / "Saves";
                if (op == 4) {
                    std::vector<std::string> names;
                    if (std::filesystem::exists(folder)) {
                        for (const auto& entry : std::filesystem::directory_iterator(folder))
                            if (entry.is_regular_file() && entry.path().extension() == ".json")
                                names.push_back(Path::ToUtf8(entry.path().stem()));
                    }
                    auto fold = [](std::string str) {
                        for (char& c : str) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
                        return str;
                    };
                    std::sort(names.begin(), names.end(), [&](const auto& a, const auto& b) {
                        return std::pair{fold(a), a} < std::pair{fold(b), b};
                    });
                    auto list = Json::Value::MakeArray();
                    for (auto& name : names) list.GetArray().emplace_back(std::move(name));
                    s_Frame->Text = Json::Stringify(list);
                    return s_Frame->Text.size();
                }
                const auto raw = input.substr(0, keyBytes);
                const auto start = raw.find_first_not_of(" \t\r\n");
                if (start == raw.npos) return uint64_t(-2);
                const auto key = raw.substr(start, raw.find_last_not_of(" \t\r\n") - start + 1);
                if (key.empty() || DataPathSegment(key, "") != key) return uint64_t(-2);
                const auto path = folder / Path::FromUtf8(key + ".json");
                switch (op) {
                case 0: return std::filesystem::is_regular_file(path);
                case 1:
                    if (!std::filesystem::is_regular_file(path)) return uint64_t(-1);
                    s_Frame->Text = File::ReadAllText(Path::ToUtf8(path));
                    return s_Frame->Text.size();
                case 2:
                    std::filesystem::create_directories(folder);
                    return File::WriteAllText(Path::ToUtf8(path), input.substr(keyBytes)) ? 0 : uint64_t(-3);
                case 3:
                    std::filesystem::remove(path);
                    return 0;
                default: return uint64_t(-2);
                }
            } catch (...) { return uint64_t(-3); }
        }


		template<auto Member>
		constexpr BoltHostFunction SlotBinding = ApiCall<Member>;
		template<bool Set>
		uint64_t WorldPosition(uint64_t id, uint64_t bits) noexcept {
#if FUNKE_WITH_2D
			if (!s_Frame || !id) return 0;
			try {
				Scene* scene = GetCurrentExecutionScene();
				if (!scene) scene = ScriptEngine::GetScene();
				EntityHandle entity = static_cast<EntityHandle>(s_Frame->Entity);
				const auto* meta = scene && s_Frame->EntityProgram
					? scene->GetRegistry().try_get<EntityMetaDataComponent>(entity) : nullptr;
				if (!meta || !meta->MetaData.RuntimeID || scene->TranslateEntityRef(id) != meta->MetaData.RuntimeID) {
					if (!ResolveEntityReference(id, scene, entity)) return 0;
				}
				auto* transform = scene->GetRegistry().try_get<Transform2DComponent>(entity);
				if (!transform) return 0;
				if constexpr (Set) {
					ScriptTransform2D::SetWorldPosition(*scene, entity, *transform,
						{ Decode<float>(bits), Decode<float>(bits >> 32) });
					return 0;
				}
				const Vec2 position = ScriptTransform2D::GetCurrentWorld(*scene, entity, *transform).Position;
				return Pack(position.x, position.y);
			} catch (...) { return 0; }
#else
			(void)id;
			(void)bits;
			return 0;
#endif
		}
		template<> constexpr BoltHostFunction SlotBinding<&NativeBindings::Transform2D_GetPosition> = WorldPosition<false>;
		template<> constexpr BoltHostFunction SlotBinding<&NativeBindings::Transform2D_SetPosition> = WorldPosition<true>;
		enum class SpriteField { PixelsPerUnit, FlipX, FlipY };
		template<SpriteField Field, bool Write>
		uint64_t SpriteValue(uint64_t id, uint64_t bits) noexcept {
#if FUNKE_WITH_2D
			if (!s_Frame) return 0;
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!ResolveEntityReference(id, scene, handle)) return 0;
			auto* sprite = scene->GetRegistry().try_get<SpriteRendererComponent>(handle);
			if (!sprite) return 0;
			if constexpr (Field == SpriteField::PixelsPerUnit) {
				if constexpr (Write) sprite->PixelsPerUnit = std::max(Decode<float>(bits), 0.0f);
				return Encode(sprite->PixelsPerUnit);
			} else {
				bool& flip = Field == SpriteField::FlipX ? sprite->FlipX : sprite->FlipY;
				if constexpr (Write) flip = bits != 0;
				return flip;
			}
#else
			(void)id;
			(void)bits;
			return 0;
#endif
		}

		constexpr BoltHostBinding s_Bindings[] = {
			{"FunkeEntity", EntityId}, {"FunkeDeltaMicros", DeltaMicros}, {"FunkeMoveRight", MoveRight},
			{"FunkeFirstUpdate", FirstUpdate}, {"FunkeReadState", ReadState}, {"FunkeWriteState", WriteState},
			{"FunkeLogValue", LogValue}, {"FunkeTranslate", Translate}, {"FunkeGetKey", GetKey},
			{"FkCoroutineClock", CoroutineClock}, {"FkCoroutineSchedule", ScheduleCoroutine},
			{"FkCustomHas", CustomHas}, {"FkCustomAdd", CustomAdd}, {"FkCustomRemove", CustomRemove},
			{"FkCustomRead", CustomRead}, {"FkCustomWrite", CustomWrite},
			{"FkManagedHas", ManagedMembership<&NativeBindings::Entity_HasComponent>},
			{"FkManagedAdd", ManagedMembership<&NativeBindings::Entity_AddComponent>},
			{"FkManagedRemove", ManagedMembership<&NativeBindings::Entity_RemoveComponent>},
			{"FkManagedToken",ManagedToken}, {"FkManagedTaskState",ManagedTaskState}, {"FkManagedTaskText",ManagedTaskText}, {"FkManagedTaskRelease",ManagedTaskRelease},
            {"FkManagedRead", ManagedField<false>}, {"FkManagedWrite", ManagedField<true>},
			{"FkWorkerCount", [](uint64_t,uint64_t)->uint64_t{return ScriptApi().JobSystem_GetWorkerCount();}},
            {"FkWorkerIndex", [](uint64_t,uint64_t)->uint64_t{return static_cast<uint64_t>(ScriptApi().JobSystem_GetCallerWorkerIndex()+1);}},
            {"FkWorkerConfigure", [](uint64_t count,uint64_t)->uint64_t{return ScriptApi().JobSystem_Reconfigure(static_cast<int>(count));}},
            {"FkWaitJob", [](uint64_t job,uint64_t)->uint64_t{ScriptApi().JobSystem_Wait(job);return 0;}},
            {"FkRememberQueryPlan",RememberQueryPlan}, {"FkQueryPartition", [](uint64_t,uint64_t)->uint64_t{return s_QueryPartition;}}, {"FkNativeStructId", NativeStructId}, {"FkOpenJobView",OpenJobView}, {"FkJobRowCount",JobRowCount}, {"FkCloseJobView",CloseJobView},
            {"FkNativeAdd", [](uint64_t e,uint64_t id)->uint64_t{return ScriptApi().Entity_AddComponentByTypeId(e,static_cast<uint32_t>(id));}},
            {"FkNativeHas", [](uint64_t e,uint64_t id)->uint64_t{return ScriptApi().Entity_HasComponentByTypeId(e,static_cast<uint32_t>(id));}},
            {"FkNativeRemove", [](uint64_t e,uint64_t id)->uint64_t{return ScriptApi().Entity_RemoveComponentByTypeId(e,static_cast<uint32_t>(id));}},
            {"FkDataAsset", DataAssetAccess},
            {"FkScriptReference", ScriptReference},
            {"FkDenseQueryColumn", DenseQueryColumn},
            {"FkSceneQueryBorrow", [](uint64_t op, uint64_t token) -> uint64_t {
                return s_Frame ? s_Frame->QueryBorrows.Call(op, token, s_Frame->Text) : 0;
            }},
            {"FkSceneQuery", SceneQuery}, {"FkQueryResult", QueryResult}, {"FkSceneInfo", SceneInfo},
			{"FkToggleSceneSystem", ToggleSceneSystem}, {"FkToggleGlobalSystem", ToggleGlobalSystem},
			{"FkSystemSceneName", SystemSceneName}, {"FkSystemEnabled", SystemEnabled},
			{"FkTouch", TouchValue}, {"FkFieldRead", FieldRead}, {"FkFieldWrite", FieldWrite},
			{"FkTakeReloadState", TakeReloadState}, {"FkContact", ContactValue}, {"FkTextByte", TextByte}, {"FkLogText", LogText},
			{"FkHasComponent", ComponentCall<&NativeBindings::Entity_HasComponent>},
			{"FkAddComponent", ComponentCall<&NativeBindings::Entity_AddComponent>},
			{"FkRemoveComponent", ComponentCall<&NativeBindings::Entity_RemoveComponent>},
			{"FkSpriteRenderer_GetPixelsPerUnit", SpriteValue<SpriteField::PixelsPerUnit, false>},
			{"FkSpriteRenderer_SetPixelsPerUnit", SpriteValue<SpriteField::PixelsPerUnit, true>},
			{"FkSpriteRenderer_GetFlipX", SpriteValue<SpriteField::FlipX, false>},
			{"FkSpriteRenderer_SetFlipX", SpriteValue<SpriteField::FlipX, true>},
			{"FkSpriteRenderer_GetFlipY", SpriteValue<SpriteField::FlipY, false>},
			{"FkSpriteRenderer_SetFlipY", SpriteValue<SpriteField::FlipY, true>},
			{"FkSaveFile", SaveFile},
            {"FkAndroidSimulate", [](uint64_t, uint64_t length) -> uint64_t {
                if (!s_Frame || length > s_Frame->Text.size()) return 0;
                ScriptEngine::DispatchAndroidMessage(s_Frame->Text.substr(0, length), s_Frame->Text.substr(length));
                return 1;
            }},
            {"FkLogLocation", [](uint64_t, uint64_t) -> uint64_t {
                if (s_Frame) s_Frame->LogFile = s_Frame->Text;
                return 0;
            }},
            {"FkOwnSceneLoad", [](uint64_t id, uint64_t keep) -> uint64_t {
                return s_Frame ? SceneLoads::Track(&s_Frame->Path, id, keep) : 0;
            }},
            {"FkWatchSceneLoads", [](uint64_t watch, uint64_t) -> uint64_t {
                if (!s_Frame) return 0;
                if (s_Frame->EntityProgram) s_Frame->EntityProgram->SceneLoads = watch != 0;
                if (s_CurrentSystem) s_CurrentSystem->Module->SceneLoads = watch != 0;
                return 0;
            }},
            {"FkEventWord", [](uint64_t index, uint64_t) -> uint64_t {
                return s_Frame ? (index == 1 ? s_Frame->Notification.Extra : s_Frame->Notification.Argument) : 0;
            }},
            {"FkEventText", [](uint64_t index, uint64_t) -> uint64_t {
                if (!s_Frame) return 0;
                s_Frame->Text = index == 1 ? s_Frame->Notification.Channel : s_Frame->Notification.Text;
                return s_Frame->Text.size();
            }},
            {"FkUiScene", [](uint64_t subscribe, uint64_t) -> uint64_t {
                if (!s_Frame) return 0;
                if (subscribe) {
                    if (s_Frame->EntityProgram) s_Frame->EntityProgram->UiEvents = true;
                    if (s_CurrentSystem) s_CurrentSystem->Module->UiEvents = true;
                }
                return reinterpret_cast<uintptr_t>(ScriptEngine::GetScene());
            }},
            {"FkApplicationDataDirectory", ApplicationDataDirectory},
            {"FkEngine_GraphicsApi", [](uint64_t, uint64_t) -> uint64_t { return static_cast<uint64_t>(Engine::GetGraphicsApi()); }},
            {"FkEngine_GpuVendor", [](uint64_t, uint64_t) -> uint64_t { return static_cast<uint64_t>(Engine::GetGpuVendor()); }},
            {"FkEngine_CpuVendor", [](uint64_t, uint64_t) -> uint64_t { return static_cast<uint64_t>(Engine::GetCpuVendor()); }},
            {"FkEngine_CpuVendorName", [](uint64_t, uint64_t) -> uint64_t {
                if (!s_Frame) return 0;
                s_Frame->Text = Engine::GetCpuVendorName();
                return s_Frame->Text.size();
            }},
			{"FkReadExtra", ReadExtra}, {"FkWriteExtra", WriteExtra},
			{"FkCreateUnnamedEntity", CreateUnnamedEntity}, {"FkDestroyEntities", DestroyEntities},
			{"FkAttachment", Attachment}, {"FkEvent", Callback}, {"FkEntityId", PersistentEntityId},
#define FUNKE_BOLT_SLOT(name) {"Fk" #name, SlotBinding<&NativeBindings::name>},
#include "Scripting/Bolt/NativeSlots.inc"
#include "Scripting/Bolt/ComponentSlots.inc"
#undef FUNKE_BOLT_SLOT
#define FUNKE_BOLT_PACKED(access, name, read, write, count, index, width, kind) \
			{"Fk" #access #name, PackedField<FieldAccess::access, &NativeBindings::read, write, count, index, width, kind>},
#include "Scripting/Bolt/PackedFields.inc"
#undef FUNKE_BOLT_PACKED
		};
