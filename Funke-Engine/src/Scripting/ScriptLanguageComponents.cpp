#include "pch.hpp"
#include "Scripting/ScriptLanguageComponents.hpp"

#include "Core/Engine.hpp"
#include "Project/FunkeProject.hpp"
#include "Scripting/ScriptCoreArtifact.hpp"
#include "Scripting/ScriptGlue.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#if FUNKE_WITH_BOLT
#include "Scripting/BoltScriptHost.hpp"
#endif

namespace Funke {

	namespace {
		std::string InstallAdvice() {
#if defined(FNK_PLATFORM_WINDOWS)
			return "Run Funke Setup of this version again, select \"C# scripting\" and restart Funke.";
#else
			return "Install the Funke package of this version again; it contains C# scripting.";
#endif
		}
	}

	std::string ScriptLanguageComponents::CheckScriptCore(const std::filesystem::path& coreAssembly) {
		const std::filesystem::path config = coreAssembly.parent_path() / (coreAssembly.stem().string() + ".runtimeconfig.json");
		std::error_code ec;
		if (!std::filesystem::is_regular_file(config, ec)) return {};
		Json::Value document;
		if (!Json::TryParse(File::ReadAllText(Path::ToUtf8(config)), document) || !document.IsObject()) {
			return Path::ToUtf8(config) + " is not valid JSON.";
		}
		const Json::Value* options = document.FindMember("runtimeOptions");
		const Json::Value* properties = options && options->IsObject() ? options->FindMember("configProperties") : nullptr;
		if (!properties || !properties->IsObject()) return {};
		const Json::Value* version = properties->FindMember(k_EngineVersionProperty);
		const Json::Value* layout = properties->FindMember(k_InteropLayoutProperty);
		if (version && version->AsStringOr() != Engine::GetVersion()) {
			return "Funke-ScriptCore belongs to engine version " + version->AsStringOr() + ", this engine is "
				+ std::string(Engine::GetVersion()) + ".";
		}
		if (layout && layout->AsIntOr(0) != k_ScriptInteropLayoutVersion) {
			return "Funke-ScriptCore has interop layout " + std::to_string(layout->AsIntOr(0)) + ", this engine needs "
				+ std::to_string(k_ScriptInteropLayoutVersion) + ".";
		}
		return {};
	}

	std::string ScriptLanguageComponents::GetScriptCoreProblem(const std::filesystem::path& coreAssembly) {
		if (coreAssembly.empty()) return "C# scripting is not installed. " + InstallAdvice();
		const std::string mismatch = CheckScriptCore(coreAssembly);
		return mismatch.empty() ? std::string{} : "The installed C# scripting does not fit this engine: " + mismatch + " " + InstallAdvice();
	}

	std::string ScriptLanguageComponents::GetProblem(EngineModule language) {
		if (!EngineModules::IsScriptingModule(language)) return {};
		if (!EngineModules::IsCompiled(language)) {
			return EngineModules::GetStatusMessage(EngineModules::GetId(language), EngineModules::Status::NotCompiled);
		}
		if (language == EngineModule::CSharp) {
			const std::filesystem::path directory = Path::FromUtf8(Path::ExecutableDir());
			return GetScriptCoreProblem(ScriptCoreArtifact::FindFirstCompleteDll({ directory, directory / ".." / "Funke-ScriptCore" }));
		}
#if FUNKE_WITH_BOLT
		if (BoltScriptHost::FindCompilerLibrary().empty()) {
			return "Bolt scripting is not installed. Install the Bolt desktop SDK from " + std::string(k_BoltSdkUrl)
				+ " or set BOLT_SDK_ROOT to its folder, then restart Funke.";
		}
#endif
		return {};
	}

	std::string ScriptLanguageComponents::GetProjectProblem(const FunkeProject& project, EngineModule language) {
		if (!project.HasModule(EngineModules::GetId(language))) return {};
		if (language == EngineModule::Bolt) {
			bool used = false;
			std::error_code ec;
			for (std::filesystem::recursive_directory_iterator it(Path::FromUtf8(project.AssetsDirectory),
					 std::filesystem::directory_options::skip_permission_denied, ec), end; !ec && !used && it != end; it.increment(ec)) {
				used = it->path().extension() == ".bolt";
			}
			if (!used) return {};
		}
		std::string problem = GetProblem(language);
		if (!problem.empty()) {
			problem += " If this project does not use the language, remove " + std::string(EngineModules::GetId(language))
				+ " under Engine Modules in the Package Manager.";
		}
		return problem;
	}

}
