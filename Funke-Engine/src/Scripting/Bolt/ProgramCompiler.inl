		struct ScriptLibrary { std::string Core, UI; std::vector<std::string> Additional; };

		const ScriptLibrary& GetScriptLibrary() {
			static const ScriptLibrary sources = [] {
				std::string declarations = "extern \"C\" ulong FkNativeInvoke(ulong slot, void* arguments, void* unused);\n";
				for (const auto& binding : s_Bindings) {
					if (std::string_view(binding.name).starts_with("Fk"))
						declarations += "extern \"C\" ulong " + std::string(binding.name) + "(ulong a, ulong b);\n";
				}
				ScriptLibrary library{
					std::string(EmbeddedSources::CorePreamble) +
						"extern \"C\" void* FkNativeStructAddress(ulong entity, ulong readOnly);\n"
						"extern \"C\" void* FkJobRows(ulong handle,ulong unused);\n" + declarations + EmbeddedSources::Core,
					EmbeddedSources::UIPreamble + declarations + EmbeddedSources::UI, {}
				};
                for (auto* module = EmbeddedSources::ExtraModules; module->Filename; ++module)
                    library.Additional.emplace_back(module->Preamble + declarations + module->Body);
                return library;
			}();
			return sources;
		}

		void CancelProgramCoroutines(Program& program);
        bool CaptureProgramReloadState(Program& program, std::unordered_map<uint64_t, std::string>& captured, std::string& error);

		bool Compile(CompilerAPI& api, BoltCompiler*& compiler, const std::string& path, bool& entityScript, std::vector<Field>& fields, std::string& error, const std::vector<ComponentUnit>* projectUnits = nullptr, Program* replacing=nullptr,bool registerLayouts=false, AotExport* aot=nullptr, const CompilerMode& mode=CurrentCompilerMode()) {
			char diagnostic[4096]{};
			const int backend = mode.Profile;
            if (!compiler) {
                int status;
                if (mode.Llvm.empty()) {
                    status = api.Create(BOLT_COMPILER_HOST_ABI, backend, s_Bindings, std::size(s_Bindings),
                        &compiler, diagnostic, sizeof(diagnostic));
                } else {
                    if (!api.CreateWithLlvm) {
                        error = "The Bolt compiler host lacks desktop Release LLVM path support: " + Path::ToUtf8(api.LibraryPath);
                        return false;
                    }
                    status = api.CreateWithLlvm(BOLT_COMPILER_HOST_ABI, backend, s_Bindings, std::size(s_Bindings),
                        Path::ToUtf8(mode.Llvm).c_str(), &compiler, diagnostic, sizeof(diagnostic));
                }
                if (status != BOLT_HOST_OK) { error = diagnostic; return false; }
                if (!api.LoggedProfile) {
                    FNK_INFO_TAG("Bolt", "Compiler profile: {}{}", backend == BOLT_HOST_RELEASE ? "LLVM Release" : "Fast-JIT",
                        mode.Llvm.empty() ? std::string{} : " using " + Path::ToUtf8(mode.Llvm));
                    api.LoggedProfile = true;
                }
            }
			if(api.BindSubmit && (api.BindSubmit(compiler,"FkSubmitJob",SubmitJob,diagnostic,sizeof(diagnostic))!=BOLT_HOST_OK
                || api.BindSubmit(compiler,"FkRunJobRanges",RunJobRanges,diagnostic,sizeof(diagnostic))!=BOLT_HOST_OK
                || api.BindSubmit(compiler,"FkNativeInvoke",Services::Call,diagnostic,sizeof(diagnostic))!=BOLT_HOST_OK
                || api.BindSubmit(compiler,"FkPolygonPoints",PolygonPoints,diagnostic,sizeof(diagnostic))!=BOLT_HOST_OK
                || api.BindSubmit(compiler,"FkConsoleIo",ConsoleIo,diagnostic,sizeof(diagnostic))!=BOLT_HOST_OK
                || api.BindSubmit(compiler,"FkConsoleExecute",ConsoleExecute,diagnostic,sizeof(diagnostic))!=BOLT_HOST_OK
                || api.BindSubmit(compiler,"FkLocale",Locales::Call,diagnostic,sizeof(diagnostic))!=BOLT_HOST_OK
                || api.BindSubmit(compiler,"FkWriteImage",WriteImage,diagnostic,sizeof(diagnostic))!=BOLT_HOST_OK
                || api.BindSubmit(compiler,"FkAssetOperation",AssetLoadCall,diagnostic,sizeof(diagnostic))!=BOLT_HOST_OK
                || api.BindSubmit(compiler,"FkRuntimeTexture",RuntimeTextureCall,diagnostic,sizeof(diagnostic))!=BOLT_HOST_OK
                || api.BindSubmit(compiler,"FkEcb",Commands::Call,diagnostic,sizeof(diagnostic))!=BOLT_HOST_OK
                || api.BindSubmit(compiler,"FkRememberUpdateSlot",RememberUpdateSlot,diagnostic,sizeof(diagnostic))!=BOLT_HOST_OK)) {
                error=diagnostic;return false;
            }
            const uint64_t jobImage = aot ? aot->Guid : s_NextJobImage.fetch_add(1);
            if (api.BindPointer && (api.BindPointer(compiler,"FkNativeStructAddress",NativeStructAddress,diagnostic,sizeof(diagnostic))!=BOLT_HOST_OK
                || api.BindPointer(compiler,"FkJobRows",JobRows,diagnostic,sizeof(diagnostic))!=BOLT_HOST_OK
                || api.BindPointer(compiler,"FkCurrentUpdateSlot",CurrentUpdateSlot,diagnostic,sizeof(diagnostic))!=BOLT_HOST_OK)) {
                error=diagnostic; return false;
            }
            std::string source = File::ReadAllText(path);
            BindNativeQueryKeys(source, false);
            const bool inheritsEmptyUpdate=source.find("OnUpdate")==source.npos;
            std::string consoleSetup;
            std::vector<std::pair<std::string, std::string>> resetCalls;
            try { BindPlayResetMethods(source, path, resetCalls); consoleSetup = BindConsoleAttributes(source, EmbeddedSources::Core); source=BindJobQueries(std::move(source)); }
            catch (const std::exception& ex) {error=path+": "+ex.what(); return false;}
            size_t body = 0;
			ScriptBase kind = ScriptBase::Procedural;
			bool hotReloadState = false;
            const auto name = ScriptClass(source, kind, &body, &hotReloadState);
			auto components = projectUnits ? *projectUnits : ComponentUnits();
			FieldList schema{name};
			AddReferences(schema, components);
            if (kind == ScriptBase::DataAsset) AddDataEnums(schema, components, source);
			BoltCompiledModule* next = nullptr;
			int status;
			const bool standaloneCommands = name.empty() && (!consoleSetup.empty() || !resetCalls.empty()) && source.find("int Main(") == source.npos;
            NativeCollectionImports nativeImports;
            nativeImports.Inspect(source);
			if (name.empty() && !ImportsFunke(source) && !nativeImports.Collections && consoleSetup.empty() && resetCalls.empty()) {
				if (aot) return aot->Write({{path.c_str(), source.data(), source.size()}}, "Program", schema.Fields, error);
				status = api.Compile(compiler, path.c_str(), source.data(), source.size(), &next, diagnostic, sizeof(diagnostic));
			} else {
				if (!api.Version || !api.CompileSources || !api.BindSubmit || !api.BindPointer || !api.VisitLayout || !api.RunPersistent || !api.VisitFields) {
					error = "Funke scripts require the Bolt desktop SDK with Funke host extensions. Loaded " + Path::ToUtf8(api.LibraryPath);
					return false;
				}
				const BoltSource asset{path.c_str(), source.data(), source.size()};
				if (!name.empty() && api.VisitFields(&asset, backend, CollectField, &schema, diagnostic, sizeof(diagnostic)) != BOLT_HOST_OK) {
					error = diagnostic;
					return false;
				}
				if (kind == ScriptBase::Component || kind == ScriptBase::DataAsset) {
					const auto found = std::find_if(components.begin(),components.end(),[&](const auto& unit){return unit.Name == name;});
					const auto guid = found != components.end() ? found->Guid : AssetRegistry::GetGUID(path);
					ComponentUnit self{guid, path, name, source, body, false, {}, kind};
					if (!BindComponent(self, schema, error)) return false;
					source = std::move(self.Source);
				} else if(kind!=ScriptBase::Job && kind!=ScriptBase::NativeStruct && kind!=ScriptBase::EnumLibrary && kind!=ScriptBase::EditorWindow) {
					if (body && source.find("async") != source.npos) {
						try { source = CoroutineLowering(source).Lower(body, name); }
						catch (const std::exception& ex) { error = path + ": " + ex.what(); return false; }
					}
					std::string accessors = FieldAccessors(schema.Fields);
					if (kind == ScriptBase::Scene || kind == ScriptBase::Global) {
						const auto match = std::find_if(components.begin(), components.end(), [&](const auto& unit) {
							return unit.Kind == kind && !unit.Managed && unit.Name == name;
						});
						if (match != components.end()) accessors += " public override string FkSystemName() {return \"" + std::to_string(match->Guid) + "\";}";
					}
					source.insert(body, accessors);
				}
				const auto& library = GetScriptLibrary();
				std::string entry = name.empty() ? std::string{} : "import Funke\nimport System.Collections.Generic\n" + (kind == ScriptBase::Entity ? EntityEntryPoint(name, hotReloadState) : kind == ScriptBase::EditorWindow ? EditorWindowEntryPoint(name) : kind == ScriptBase::DataAsset ? "public static class FunkeScriptEntry { public: int Main() {" + name + " asset; asset.FkSetGuid(Funke.FkDataStorage.Current()); if (Funke.FunkeApiTypes.EventId() == 22ul) asset.FkDescribeEnums(); else asset.OnValidate(); return 0;} }" : (kind == ScriptBase::Component || kind == ScriptBase::NativeStruct || kind==ScriptBase::Job || kind==ScriptBase::EnumLibrary) ? "public static class FunkeScriptEntry { public: int Main() { return 0; } }" : SystemEntryPoint(name, kind));

				if (standaloneCommands)
                    entry = consoleSetup.empty()
                        ? "import Funke\npublic static class FunkeScriptEntry { public: int Main() { return 0; } }"
                        : "import Funke\npublic static class FunkeScriptEntry { public: int Main() { Funke.DevConsole.FkDispatch(); return 0; } }";
                if (!consoleSetup.empty()) {
                    auto& programSource = entry.empty() ? source : entry;
                    const auto main = programSource.find("int Main()");
                    if (main != std::string::npos) programSource.insert(programSource.find('{', main) + 1, consoleSetup + "if(Funke.FunkeApiTypes.EventId()==62ul){Funke.DevConsole.FkDispatch();return 0;}");
                }

                std::string jobs(EmbeddedSources::Jobs);
                if (api.RunBatch) jobs.insert(0, "#define FunkeBoltRepeatCallbacks\n");
                constexpr std::string_view marker = "/*module*/0ul";
                const auto imageId = std::to_string(jobImage) + "ul";
                std::string imageSource;
                if (backend == BOLT_HOST_DEBUG && !aot) {
                    // Fast-JIT can relocate a scalar local in a non-generic method. Changing
                    // the literal inside the generic jobs library invalidates the whole image.
                    imageSource = "namespace Funke.Jobs;\npublic static class FkJobImage {\n"
                        "    public static ulong Id() { ulong id = " + imageId + "; return id; }\n}\n";
                    jobs.replace(jobs.find(marker), marker.size(), "FkJobImage.Id()");
                } else {
                    jobs.replace(jobs.find(marker), marker.size(), imageId);
                }
                std::vector<BoltSource> units;
                std::vector<const char*> libraries;
                auto addLibrary = [&](const char* filename, std::string_view contents) {
                    units.push_back({filename, contents.data(), contents.size()});
                    libraries.push_back(filename);
                };
                addLibrary("<Funke>/Jobs.bolt", jobs);
                addLibrary("<Funke>/Components.bolt", k_ComponentNamespace);
                addLibrary("<Funke>/Coroutines.bolt", k_CoroutineNamespace);
                const auto assetIndex = units.size();
                units.push_back({path.c_str(), source.data(), source.size()});
                addLibrary("<Funke>/ScriptCore.bolt", library.Core);
                addLibrary("<Funke>/UI.bolt", library.UI);
                const auto entryIndex = units.size();
                if (!entry.empty())
                    units.push_back({"<Funke>/Entry.bolt", entry.data(), entry.size()});
                if (!imageSource.empty())
                    units.push_back({"<Funke>/JobImage.bolt", imageSource.data(), imageSource.size()});
                for (size_t i = 0; i < library.Additional.size(); ++i)
                    addLibrary(EmbeddedSources::ExtraModules[i].RuntimePath, library.Additional[i]);

                // User code, generated dispatch and job-generation operands remain compilation roots.
                if (backend == BOLT_HOST_DEBUG && !aot && api.SetLibrarySources &&
                    api.SetLibrarySources(compiler, libraries.data(), libraries.size(), diagnostic, sizeof(diagnostic)) != BOLT_HOST_OK) {
                    error = diagnostic;
                    return false;
                }
				for (auto& unit : components) {
					if (unit.Name == name && unit.Kind == kind && !unit.Managed) continue;
					BindNativeQueryKeys(unit.Source, unit.Managed);
					if(unit.Source.find("IJobQuery")!=unit.Source.npos) {
                        try {unit.Source=BindJobQueries(std::move(unit.Source));}
                        catch(const std::exception& ex){error=unit.Path+": "+ex.what(); return false;}
                    }
                    FieldList componentFields{unit.Name};
					AddReferences(componentFields, components);
					if (unit.Kind == ScriptBase::DataAsset) AddDataEnums(componentFields, components, unit.Source);
					if (!BindComponent(unit, componentFields, error)) return false;
                    try { if (!unit.Managed) BindPlayResetMethods(unit.Source, unit.Path, resetCalls); }
                    catch (const std::exception& ex) { error = unit.Path + ": " + ex.what(); return false; }
                    units.push_back({unit.Path.c_str(), unit.Source.data(), unit.Source.size()});
                    nativeImports.Inspect(unit.Source);
				}
                // The SDK eagerly specializes native container implementations even for scripts that never reference them.
                std::erase_if(units, [&](const BoltSource& unit) {
                    const std::string_view path = unit.name;
                    return (path == "<Funke>/NativeCollections.bolt" && !nativeImports.Collections) ||
                        (path == "<Funke>/Interop.bolt" && !nativeImports.Interop);
                });
                if (!resetCalls.empty()) {
                    std::sort(resetCalls.begin(), resetCalls.end());
                    std::string invoke = "if(Funke.FunkeApiTypes.EventId()==64ul){";
                    for (const auto& [method, call] : resetCalls) invoke += call;
                    invoke += "return 0;}";
                    auto& mainSource = entry.empty() ? source : entry;
                    const auto main = mainSource.find("int Main()");
                    if (main == std::string::npos) { error = path + ": cannot locate the play reset entry point"; return false; }
                    mainSource.insert(mainSource.find('{', main)+1, invoke);
                    if (entry.empty()) units[assetIndex] = {path.c_str(), source.data(), source.size()};
                    else units[entryIndex] = {"<Funke>/Entry.bolt", entry.data(), entry.size()};
                }
				if (aot) {
                    if (!aot->Write(units, name.empty() && !standaloneCommands ? "Program" : "FunkeScriptEntry", schema.Fields, error))
                        return false;
                    auto hasStruct = [](std::string_view contents) {
                        const auto declarations = ScriptDeclarations(contents);
                        return std::any_of(declarations.begin(), declarations.end(), [](const auto& decl) {
                            return decl.Kind == ScriptBase::NativeStruct;
                        });
                    };
                    if (!hasStruct(source) && std::none_of(components.begin(), components.end(),
                        [&](const auto& unit) { return hasStruct(unit.Source); })) return true;
                }
                status = api.CompileSources(compiler, units.data(), units.size(), name.empty() && !standaloneCommands ? nullptr : "FunkeScriptEntry", &next, diagnostic, sizeof(diagnostic));
			}
			if (status == BOLT_HOST_OK) {
				std::vector<NativeStructLayout> layouts;
                std::set<std::string> visited;
                auto collect=[&](const std::string& unitPath,const std::string& contents) {
                    if(contents.find("IComponent")==contents.npos)return true;
                    for(const auto& decl:ScriptDeclarations(contents)) {
                        if(decl.Kind!=ScriptBase::NativeStruct || !visited.insert(decl.Name).second)continue;
                        ComponentUnit unit{}; unit.Path=unitPath; unit.Name=decl.Name;
                        if(!ReadNativeStruct(unit,api.VisitLayout,next,layouts,error))return false;
                    }
                    return true;
                };
                for(const auto& unit:components) {
                    const bool ok=unit.Managed ? unit.Kind!=ScriptBase::NativeStruct || ReadNativeStruct(unit,api.VisitLayout,next,layouts,error,aot != nullptr)
                        : collect(unit.Path,unit.Source);
                    if(!ok){api.Release(next);return false;}
                }
                if(!collect(path,source)){api.Release(next);return false;}
                if (aot) {
                    api.Release(next);
                    auto catalog = Json::Value::MakeArray();
                    for (const auto& layout : layouts) {
                        auto row = Json::Value::MakeObject();
                        row.AddMember("name", layout.Name);
                        row.AddMember("size", static_cast<uint64_t>(layout.Size));
                        row.AddMember("alignment", static_cast<uint64_t>(layout.Alignment));
                        row.AddMember("fields", layout.Fields);
                        row.AddMember("managed", std::any_of(components.begin(), components.end(),
                            [&](const auto& unit) { return unit.Managed && unit.Name == layout.Name; }));
                        catalog.Append(std::move(row));
                    }
                    if (File::WriteAllText(Path::ToUtf8(aot->Directory / "layouts.json"), Json::Stringify(catalog))) return true;
                    error = "Cannot stage Bolt component layouts for " + path;
                    return false;
                }
                std::unordered_map<uint64_t, std::string> captured;
                if (replacing && replacing->Active && replacing->HotReloadState && hotReloadState &&
                    !CaptureProgramReloadState(*replacing, captured, error)) {
                    api.Release(next);
                    return false;
                }
                if((replacing || registerLayouts) && !InstallNativeStructs(layouts,error)){api.Release(next);return false;}
                if (replacing && replacing->Active) CancelProgramCoroutines(*replacing);
				status = api.Load(compiler, next, diagnostic, sizeof(diagnostic));
				if(status==BOLT_HOST_OK && replacing) {
					if (replacing->Active) {
                        ReleaseConsoleCommands(replacing);
                        SceneLoads::ReleaseGeneration(&replacing->Path);
                        AssetLoads::ReleaseGeneration(&replacing->Path);
                        RuntimeTextures::ReleaseGeneration(&replacing->Path);
                    }
                    replacing->HasPlayReset = !resetCalls.empty();
                    replacing->HotReloadState = hotReloadState && kind == ScriptBase::Entity;
                    replacing->ReloadStates = std::move(captured);
                    replacing->InheritsEmptyUpdate=kind==ScriptBase::Entity && inheritsEmptyUpdate;
                    std::fill(replacing->UpdateSlots.begin(), replacing->UpdateSlots.end(), nullptr);
                    std::fill(replacing->ReadySlots.begin(),replacing->ReadySlots.end(),0);
                    std::fill(replacing->WatchedSlots.begin(),replacing->WatchedSlots.end(),0);
                    auto owner=std::make_shared<JobImage>();
                    owner->Id=jobImage;owner->Release=api.Release;owner->Image=next;
                    owner->Library=Platform::LoadSharedLibrary(api.LibraryPath);
                    {std::lock_guard lock(s_JobImagesMutex);s_JobImages.emplace(jobImage,owner);}
                    replacing->Jobs=std::move(owner);
                } else api.Release(next);
			}
			if (status != BOLT_HOST_OK) {
				error = diagnostic;
				return false;
			}
			entityScript = kind == ScriptBase::Entity;
			fields = std::move(schema.Fields);
			return true;
		}
