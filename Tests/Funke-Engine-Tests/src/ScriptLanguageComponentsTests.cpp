#include <doctest/doctest.h>

#include "Core/Engine.hpp"
#include "Project/FunkeProject.hpp"
#include "Scripting/ScriptGlue.hpp"
#include "Scripting/ScriptLanguageComponents.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"

#include <chrono>
#include <filesystem>
#include <string>

using namespace Funke;

TEST_CASE("Script language components: a ScriptCore of another engine or interop layout is refused before it loads") {
	const std::filesystem::path root = std::filesystem::temp_directory_path()
		/ ("FunkeLanguages_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	std::filesystem::create_directories(root / "Assets");
	const std::filesystem::path core = root / "Funke-ScriptCore.dll";
	const auto check = [&](const std::string& version, int layout) {
		REQUIRE(File::WriteAllText(Path::ToUtf8(root / "Funke-ScriptCore.runtimeconfig.json"),
			R"({"runtimeOptions":{"configProperties":{"Funke.EngineVersion":")" + version + R"(","Funke.InteropLayout":)" + std::to_string(layout) + "}}}"));
		return ScriptLanguageComponents::CheckScriptCore(core);
	};
	const std::string version(Engine::GetVersion());
	CHECK(check(version, k_ScriptInteropLayoutVersion).empty());
	CHECK(check("1.2.3", k_ScriptInteropLayoutVersion).find("1.2.3") != std::string::npos);
	const std::string layout = check(version, k_ScriptInteropLayoutVersion - 1);
	CHECK(layout.find(std::to_string(k_ScriptInteropLayoutVersion - 1)) != std::string::npos);
	CHECK(ScriptLanguageComponents::GetScriptCoreProblem(core).find("does not fit this engine") != std::string::npos);
	CHECK(ScriptLanguageComponents::GetScriptCoreProblem({}).find("C# scripting is not installed") != std::string::npos);
	// Without the record the handshake after loading decides.
	REQUIRE(File::WriteAllText(Path::ToUtf8(root / "Funke-ScriptCore.runtimeconfig.json"), R"({"runtimeOptions":{}})"));
	CHECK(ScriptLanguageComponents::CheckScriptCore(core).empty());

	// The ScriptCore next to this test carries the record and fits.
	CHECK(ScriptLanguageComponents::GetProblem(EngineModule::CSharp).empty());

	FunkeProject project;
	project.AssetsDirectory = Path::ToUtf8(root / "Assets");
	project.Modules = { "Funke.2D" };
	CHECK(ScriptLanguageComponents::GetProjectProblem(project, EngineModule::CSharp).empty());
	// Bolt enabled but unused: no reason to ask for its SDK.
	project.Modules = { "Funke.2D", "Funke.Scripting.Bolt" };
	CHECK(ScriptLanguageComponents::GetProjectProblem(project, EngineModule::Bolt).empty());
	std::error_code ec;
	std::filesystem::remove_all(root, ec);
}
