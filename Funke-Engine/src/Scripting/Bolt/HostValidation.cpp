#include "pch.hpp"
#include "Scripting/BoltScriptHost.hpp"
#include "Scripting/Bolt/HostValidation.hpp"
#include "Scripting/Bolt/EmbeddedSources.hpp"
#include "Scripting/Bolt/EntityScriptSource.hpp"
#include "Scripting/Bolt/InspectorSource.hpp"
#include "Scripting/Bolt/ComponentSource.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Core/Platform.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include <charconv>
#include <map>
#include <unordered_set>

namespace Funke::BoltScriptHost {
	static bool ValidateUnits(const std::vector<std::string>& paths, std::string& error, bool standaloneSet, std::vector<ComponentUnit> components, const std::filesystem::path& aotDirectory, const CompilerMode& mode=CurrentCompilerMode()) {
		if (standaloneSet) {
			for (const auto& path : paths) {
				auto source = File::ReadAllText(path);
				auto kind = ScriptBase::Procedural;
				size_t body = 0;
				auto name = ScriptClass(source,kind,&body);
				const bool library = kind == ScriptBase::Component || kind == ScriptBase::NativeStruct || kind == ScriptBase::Job || kind == ScriptBase::DataAsset || kind == ScriptBase::EnumLibrary;
				if (!library && kind != ScriptBase::Scene && kind != ScriptBase::Global) continue;
				Json::Value meta;
				std::string diagnostic;
				if (!Json::TryParse(File::ReadAllText(path+".meta"),meta,&diagnostic)) { error=path+": "+diagnostic; return false; }
				auto id = meta.FindMember("AssetGUID");
				if (!id) id = meta.FindMember("uuid");
				uint64_t guid = id ? id->AsUInt64Or(0) : 0;
				if (id && id->IsString()) {
					const auto raw=id->AsStringOr();
					auto parsed=std::from_chars(raw.data(),raw.data()+raw.size(),guid);
					if (parsed.ec!=std::errc{} || parsed.ptr!=raw.data()+raw.size()) guid=0;
				}
				if (!guid) {error = path + ": missing component asset GUID"; return false;}
				if (library) components.push_back({guid,path,std::move(name),std::move(source),body,false,{},kind});
				else components.push_back(SystemDeclaration(guid,path,name,kind));
			}
		}
        if (!aotDirectory.empty()) {
            std::error_code ec;
            std::filesystem::create_directories(aotDirectory, ec);
            const auto toolPath = FindCompilerLibrary().parent_path() /
#ifdef FNK_PLATFORM_WINDOWS
                "bolt.exe";
#else
                "bolt";
#endif
            if (!File::WriteAllText(Path::ToUtf8(aotDirectory / "compiler.json"),
                                    Json::Stringify(Json::Value(Path::ToUtf8(toolPath))))) {
                error = "Cannot stage Bolt compiler path";
                return false;
            }
            auto bindings = Json::Value::MakeArray();
            for (const auto& binding : HostBindings()) bindings.Append(Json::Value(std::string(binding.name)));
            if (ec || !File::WriteAllText(Path::ToUtf8(aotDirectory / "bindings.json"), Json::Stringify(bindings))) {
                error = "Cannot stage Bolt host bindings";
                return false;
            }
        }
		return CompileValidationUnits(paths, error, standaloneSet ? &components : nullptr, aotDirectory, mode);
	}

	bool ValidateFiles(const std::vector<std::string>& paths, std::string& error, bool standaloneSet) {
        return ValidateUnits(paths, error, standaloneSet, {}, {});
    }

    bool ValidateFiles(const std::vector<std::string>& paths, std::string& error, bool standaloneSet, const std::filesystem::path& aotDirectory) {
		return ValidateUnits(paths, error, standaloneSet, {}, aotDirectory);
	}

	static bool ValidateMixedUnits(const std::vector<std::string>& paths, const std::filesystem::path& core,
		const std::filesystem::path& assembly, std::string& error, const std::filesystem::path& aotDirectory, const CompilerMode& mode) {
        if (aotDirectory.empty() && ValidateUnits(paths, error, true, {}, {}, mode)) return true;
		using Describe = const char* (*)(const char*);
		auto describe = reinterpret_cast<Describe>(ScriptEngine::GetCoreEntryPoint(core,
			"Funke.Interop.ScriptInstanceManager", "DescribeBoltAssembly"));
		if (!describe) return !aotDirectory.empty() && ValidateUnits(paths, error, true, {}, aotDirectory, mode);
		const auto* json = describe(Path::ToUtf8(assembly).c_str());
		std::vector<ComponentUnit> components;
		if (!json || !ReadManagedComponentSchema(json, components) || components.empty())
            return !aotDirectory.empty() && ValidateUnits(paths, error, true, {}, aotDirectory, mode);
		error.clear();
		return ValidateUnits(paths, error, true, std::move(components), aotDirectory, mode);
	}

    bool ValidateMixedFiles(const std::vector<std::string>& paths, const std::filesystem::path& core,
		const std::filesystem::path& assembly, std::string& error, const std::filesystem::path& aotDirectory) {
        return ValidateMixedUnits(paths, core, assembly, error, aotDirectory, CurrentCompilerMode());
    }

    bool ValidateBuildFiles(const std::vector<std::string>& paths, const std::filesystem::path& core,
        const std::filesystem::path& assembly, const std::filesystem::path& aotDirectory,
        const std::filesystem::path& llvmLibrary, std::string& error) {
        const CompilerMode mode{llvmLibrary.empty() ? BOLT_HOST_DEBUG : BOLT_HOST_RELEASE, llvmLibrary};
        if (assembly.empty()) return ValidateUnits(paths, error, true, {}, aotDirectory, mode);
        return ValidateMixedUnits(paths, core, assembly, error, aotDirectory, mode);
    }

    bool ValidateMixedFiles(const std::vector<std::string>& paths, const std::filesystem::path& core,
        const std::filesystem::path& assembly, std::string& error) {
        return ValidateMixedFiles(paths, core, assembly, error, {});
    }
} // namespace Funke::BoltScriptHost
