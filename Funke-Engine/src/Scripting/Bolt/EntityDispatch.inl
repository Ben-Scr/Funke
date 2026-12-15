	void Dispatch(ScriptInstance& instance, EntityHandle entity, Event event, const Contact& contact) {
		if (event==Event::Update && !s_Frame && instance.GetCallbackMask()<s_DispatchSlots.size()) {
            const auto& cached=s_DispatchSlots[instance.GetCallbackMask()];
            if (cached.Owner==ScriptEngine::GetScene() && cached.Entity==static_cast<uint32_t>(entity) &&
                cached.Module && *cached.Identity==instance.GetClassName()) {
                auto& program=*cached.Module;
                if (!program.Active || program.ComponentOnly) return;
                if (program.EntityScript) {
                    if (program.InheritsEmptyUpdate && instance.HasStarted() && program.ReadySlots[cached.Attachment]) return;
                    PendingCall call{cached.Owner,*cached.Identity,program,
                        {cached.Entity,instance.HasStarted(),instance.GetBoltState(),event,cached.Attachment,contact,{},program.Path,*cached.Identity,program.Fields}};
                    InvokeEntity(call);
                    if (!s_Pending.empty()) DrainPendingEntities();
                    return;
                }
            }
        }
        if (event != Event::Update && event != Event::Enable && !s_Programs.contains(instance.GetClassName())) return;
		auto [it, inserted] = s_Programs.try_emplace(instance.GetClassName());
		Program& program = it->second;
		if (inserted) Refresh(it->first, program, true);
		if (!program.Active || program.ComponentOnly) return;
		if (!program.EntityScript && event != Event::Update) return;
		const auto key = std::make_pair(static_cast<const Scene*>(ScriptEngine::GetScene()), static_cast<uint32_t>(entity));
		uint64_t attachment = 0;
		if (program.EntityScript) {
			auto found = program.Attachments.find(key);
			if (found == program.Attachments.end()) {
				if (event != Event::Update && event != Event::Enable) return;
				const bool reuse = !program.FreeAttachments.empty();
				const auto index = reuse ? program.FreeAttachments.back() : program.NextAttachment;
				if (index >= INT32_MAX) return;
				if (!reuse) { program.UpdateSlots.resize(index + 1); program.ReadySlots.resize(index + 1); program.WatchedSlots.resize(index+1); program.DispatchTokens.resize(index+1,UINT32_MAX); }
				found = program.Attachments.emplace(key, index).first;
				if (reuse) program.FreeAttachments.pop_back();
				else ++program.NextAttachment;
			}
			attachment = found->second;
            auto& token=program.DispatchTokens[attachment];
            if (event==Event::Update && !s_Frame) {
                if (token==UINT32_MAX) {
                    if (!s_FreeDispatchSlots.empty()) {
                        token=s_FreeDispatchSlots.back(); s_FreeDispatchSlots.pop_back();
                    } else if (s_DispatchSlots.size()<UINT32_MAX) {
                        token=static_cast<uint32_t>(s_DispatchSlots.size()); s_DispatchSlots.emplace_back();
                    }
                    if (token!=UINT32_MAX) s_DispatchSlots[token]={ScriptEngine::GetScene(),static_cast<uint32_t>(entity),&it->first,&program,attachment};
                }
                instance.SetCallbackMask(token);
            }
            if (event==Event::Destroy && token!=UINT32_MAX) {
                s_DispatchSlots[token]={}; s_FreeDispatchSlots.push_back(token); token=UINT32_MAX;
            }
            if (event==Event::Update && program.InheritsEmptyUpdate && instance.HasStarted()
                && !s_Frame && program.ReadySlots[attachment]) return;
            if (event == Event::Destroy) {
				s_Coroutines.erase({ScriptEngine::GetScene(), static_cast<uint32_t>(entity), it->first, 0});
				program.Attachments.erase(found);
                program.ReloadStates.erase(attachment);
			}
		}
		PendingCall call{ScriptEngine::GetScene(), it->first, program,
			{static_cast<uint32_t>(entity), instance.HasStarted(), instance.GetBoltState(), event, attachment, contact, {}, program.Path, it->first, program.Fields}};
		// Nested notifications run after the callback releases its Bolt object and execution lock.
		if (s_Frame) { s_Pending.push_back(std::move(call)); return; }
		InvokeEntity(call);
		DrainPendingEntities();
	}

	static void InvokeEntity(PendingCall& call) {
		Frame& frame = call.Context;
		Program& program = call.Script;
        frame.PumpingActive=frame.Callback==Event::PumpUpdate || frame.Callback==Event::PumpFixed;
		const auto entity = static_cast<EntityHandle>(frame.Entity);
		if (frame.Callback != Event::Destroy && (!call.Owner || !call.Owner->IsValid(entity))) return;
		const auto previousState = frame.State;
		frame.EntityProgram = &program;
		if (frame.Attachment && frame.Attachment < program.UpdateSlots.size()) {
			auto& slot = program.UpdateSlots[frame.Attachment];
			frame.UpdateSlot = slot;
            if (frame.Callback==Event::Update) frame.Pump={slot,0,0,static_cast<uint32_t>(Event::Update),0,0};
            else if (frame.PumpingActive) frame.Pump={slot,s_Epoch,s_CoroutineDelta,static_cast<uint32_t>(frame.Callback),program.WatchedSlots[frame.Attachment],1};
            if (frame.Callback == Event::Destroy || frame.Callback == Event::Disable) program.ReadySlots[frame.Attachment]=0;
            if (frame.Callback == Event::Destroy) { slot=nullptr; program.WatchedSlots[frame.Attachment]=0; }
		}
		s_Frame = &frame;
		int32_t code = 0;
		char diagnostic[2048];
		const int status = RunProgram(program, program.EntityScript, code, diagnostic, sizeof(diagnostic));
		s_Frame = nullptr;
		if (frame.Callback == Event::Destroy && status == BOLT_HOST_OK && code == 0 && frame.Attachment)
			program.FreeAttachments.push_back(frame.Attachment);
		if (status != BOLT_HOST_OK || code != 0) {
			if (!program.ReportedRunError) {
				program.ReportedRunError = true;
				FNK_ERROR_TAG("Bolt", "{} on entity {} returned {}: {}", program.Path, frame.Entity, code, diagnostic);
			}
			return;
		}
		if (frame.Callback==Event::Update && frame.Attachment) program.ReadySlots[frame.Attachment]=1;
        if ((frame.Started || frame.Callback != Event::Update) && frame.State == previousState) return;
		if (!call.Owner->IsValid(entity) || !call.Owner->HasComponent<ScriptComponent>(entity)) return;
		for (auto& live : call.Owner->GetComponent<ScriptComponent>(entity).Scripts) {
			if (live.GetType() != ScriptType::Bolt || live.GetClassName() != call.Identity) continue;
			if (frame.Callback == Event::Update) live.MarkStarted();
			if (frame.State != previousState) live.SetBoltState(frame.State);
			break;
		}
	}

	static void DrainPendingEntities() {
		while (!s_Pending.empty()) {
			auto next = std::move(s_Pending.front());
			s_Pending.pop_front();
			if (!next.Owner) {
                std::optional<SceneExecutionScope> scope;
                auto* previousScene = ScriptEngine::GetScene();
                if (next.EventScene) {
                    scope.emplace(*next.EventScene);
                    ScriptEngine::SetScene(next.EventScene);
                }
				next.Context.EntityProgram = &next.Script;
				s_Frame = &next.Context;
				int32_t code = 0;
				char diagnostic[2048]{};
				const int status = RunProgram(next.Script, true, code, diagnostic, sizeof(diagnostic));
				s_Frame = nullptr;
                ScriptEngine::SetScene(previousScene);
				if (status != BOLT_HOST_OK || code != 0)
					FNK_ERROR_TAG("Bolt", "{} application event returned {}: {}", next.Identity, code, diagnostic);
				continue;
			}
			SceneExecutionScope scope(*next.Owner);
			Scene* previous = ScriptEngine::GetScene();
			ScriptEngine::SetScene(next.Owner);
			InvokeEntity(next);
			ScriptEngine::SetScene(previous);
		}
	}

	static void InspectAttachment(Entity entity, const std::string& identity, Event event, Inspection request) {
		if (s_Frame || !entity.HasComponent<ScriptComponent>()) return;
		auto program = s_Programs.find(identity);
		if (program == s_Programs.end() || !program->second.EntityScript) return;
		Scene* scene = entity.GetScene();
		if (!scene || !program->second.Attachments.contains({scene, static_cast<uint32_t>(entity.GetHandle())})) return;
		SceneExecutionScope scope(*scene);
		Scene* previous = ScriptEngine::GetScene();
		ScriptEngine::SetScene(scene);
		s_Inspection = request;
		ScriptInstance attachment(identity, ScriptType::Bolt);
		Dispatch(attachment, entity.GetHandle(), event);
		s_Inspection = {};
		ScriptEngine::SetScene(previous);
	}

	std::vector<Field> GetFields(Entity entity, const std::string& identity) {
		if (!entity.HasComponent<ScriptComponent>()) return {};
		std::vector<Field> result;
		auto program = s_Programs.find(identity);
		if (program != s_Programs.end() && program->second.Active) {
			result = program->second.Fields;
#ifdef FUNKE_BOLT_AOT
        } else if (const auto* module = FindAotModule(identity)) {
            result = module->Fields;
#elif defined(FNK_PLATFORM_WINDOWS)
        } else if (IsWindowsAotPlayer()) {
            WindowsFields(identity, result);
#endif
        } else {
			const auto path = ResolveAsset(identity);
			if (path.empty()) return {};
			std::error_code ec;
			const auto time = std::filesystem::last_write_time(Path::FromUtf8(path), ec);
			auto& cached = s_Schemas[identity];
			if (ec) return {};
			if (cached.Path != path || cached.Modified != time) {
				cached = {path, time};
				std::string error;
				if (s_API.Open(error) && s_API.VisitFields) {
					const auto source = File::ReadAllText(path);
					ScriptBase kind = ScriptBase::Procedural;
					FieldList list{ScriptClass(source, kind)};
					AddReferences(list, ComponentUnits());
					BoltSource unit{path.c_str(), source.data(), source.size()};
					char diagnostic[1024]{};
					if (!list.Owner.empty() && s_API.VisitFields(&unit, CurrentCompilerMode().Profile, CollectField, &list,
						diagnostic, sizeof(diagnostic)) == BOLT_HOST_OK) cached.Fields = std::move(list.Fields);
				}
			}
			result = cached.Fields;
		}
		if (result.empty()) return result;
		const auto& values = entity.GetComponent<ScriptComponent>().PendingFieldValues;
		for (auto& field : result) {
			if (auto value = values.find(identity + "." + field.Name); value != values.end()) field.Value = value->second;
		}
		InspectAttachment(entity, identity, Event::Inspect, {nullptr, &result});
		return result;
	}

	void ApplyField(Entity entity, const std::string& identity, const std::string& name) {
		InspectAttachment(entity, identity, Event::ApplyField, {&name, nullptr});
	}
