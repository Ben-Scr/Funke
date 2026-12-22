#include "pch.hpp"
#include "Commands/ScriptFieldChecks.hpp"
#include "Commands/CommandHelpers.hpp"

#include "Core/EngineModules.hpp"
#include "Project/FunkeProject.hpp"
#include "Scripting/ScriptCoreArtifact.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"

#include <filesystem>
#include <optional>

namespace Funke::Cli {

	namespace {
		// The active configuration's assembly, else the newest one another configuration built.
		std::filesystem::path FindGameAssembly(const FunkeProject& project) {
			std::error_code error;
			const std::filesystem::path preferred = Path::FromUtf8(project.GetUserAssemblyOutputPath());
			if (std::filesystem::is_regular_file(preferred, error)) return preferred;
			std::filesystem::path newest;
			std::filesystem::file_time_type newestTime{};
			for (std::filesystem::directory_iterator it(preferred.parent_path().parent_path(), error), end; !error && it != end; it.increment(error)) {
				const std::filesystem::path candidate = it->path() / preferred.filename();
				std::error_code fileError;
				const auto time = std::filesystem::last_write_time(candidate, fileError);
				if (fileError || (!newest.empty() && time <= newestTime)) continue;
				newest = candidate;
				newestTime = time;
			}
			return newest;
		}

		std::string FindScriptNewerThan(const std::filesystem::path& assets, std::filesystem::file_time_type built) {
			std::error_code error;
			for (std::filesystem::recursive_directory_iterator it(assets, std::filesystem::directory_options::skip_permission_denied, error), end;
				!error && it != end; it.increment(error)) {
				if (it->path().extension() != ".cs") continue;
				std::error_code fileError;
				if (it->last_write_time(fileError) > built && !fileError) return Path::ToUtf8(it->path().filename());
			}
			return {};
		}
	}

	ScriptFieldChecks::ScriptFieldChecks(const FunkeProject& project) {
		const std::filesystem::path assembly = FindGameAssembly(project);
		if (assembly.empty()) {
			m_UnavailableReason = "the C# scripts are not built";
			return;
		}
		std::error_code error;
		const std::string changed = FindScriptNewerThan(Path::FromUtf8(project.AssetsDirectory), std::filesystem::last_write_time(assembly, error));
		if (!changed.empty()) {
			m_UnavailableReason = changed + " changed since the C# scripts were built";
			return;
		}
		const std::filesystem::path core = Path::FromUtf8(Path::ExecutableDir()) / ScriptCoreArtifact::DllFilename;
		const std::filesystem::path gameCore = assembly.parent_path() / ScriptCoreArtifact::DllFilename;
		if (std::filesystem::exists(gameCore, error)
			&& File::ReadAllBytes(Path::ToUtf8(gameCore)) != File::ReadAllBytes(Path::ToUtf8(core))) {
			m_UnavailableReason = "the C# scripts were built against a different engine version";
			return;
		}

		QuietEngineLog quiet;
		EngineModules::ActivateAllCompiled();
		ScriptEngine::LoadCoreAssembly(Path::ToUtf8(core));
		if (!ScriptEngine::IsInitialized()) {
			m_UnavailableReason = "the .NET runtime did not start (rerun with --verbose)";
			return;
		}
		const auto entryPoint = [&](std::string_view name) {
			return ScriptEngine::GetUnmanagedEntryPoint(core, "Funke-ScriptCore", "Funke.Interop.ScriptInstanceManager", name);
		};
		using OpenFn = int (*)(const char* assemblyPath, char* error, int capacity);
		const auto open = reinterpret_cast<OpenFn>(entryPoint("OpenFieldChecks"));
		const auto check = reinterpret_cast<CheckFieldFn>(entryPoint("CheckFieldValue"));
		if (!open || !check) {
			m_UnavailableReason = "Funke-ScriptCore has no field checks (rebuild it with the engine)";
			return;
		}
		char openError[4096]{};
		if (open(Path::ToUtf8(std::filesystem::absolute(assembly, error)).c_str(), openError, static_cast<int>(sizeof(openError))) != 1) {
			m_UnavailableReason = std::string("the script assembly did not load: ") + openError;
			return;
		}
		m_Check = check;
	}

	ScriptFieldChecks::Result ScriptFieldChecks::Check(const std::string& className, const std::string& field,
		const std::string& value, bool dataAsset) const {
		Result result;
		const char* json = m_Check ? m_Check(className.c_str(), field.c_str(), value.c_str(), dataAsset ? 1 : 0) : nullptr;
		Json::Value root;
		if (!json || !Json::TryParse(json, root, nullptr) || !root.IsObject()) return result;
		const auto flag = [&](const char* key) {
			const Json::Value* member = root.FindMember(key);
			return member && member->AsBoolOr(false);
		};
		result.ClassFound = flag("class");
		result.FieldFound = flag("field");
		if (const Json::Value* issues = root.FindMember("issues"); issues && issues->IsArray()) {
			const auto text = [](const Json::Value& issue, const char* key) {
				const Json::Value* member = issue.FindMember(key);
				return member ? member->AsStringOr() : std::string();
			};
			for (const Json::Value& issue : issues->GetArray()) {
				result.Issues.push_back({ text(issue, "kind"), text(issue, "at"), text(issue, "text") });
			}
		}
		return result;
	}

} // namespace Funke::Cli
