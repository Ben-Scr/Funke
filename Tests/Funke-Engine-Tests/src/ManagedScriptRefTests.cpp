#include <doctest/doctest.h>
#include "Components/General/Transform2DComponent.hpp"
#include "Core/Application.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Utils/Process.hpp"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <tuple>

// A scene's scripts are created, filled from their saved fields and woken in three passes, so a serialized field
// that points at a script on another entity resolves whichever entity the scene visits first. Opt-in like the
// assembly swap test because it starts .NET and runs dotnet build:
//   $env:FUNKE_TEST_MANAGED_RELOAD = "1"   (or the path of a Funke-ScriptCore.dll)
//   scripts\dev\Test.ps1 -Suite Engine -Filter "*script references*"
namespace {
	using namespace Funke;
	namespace fs = std::filesystem;

	fs::path ResolveRefsScriptCore()
	{
		const char* requested = std::getenv("FUNKE_TEST_MANAGED_RELOAD");
		if (requested && std::string_view(requested) != "1") return Path::FromUtf8(requested);
		return Path::FromUtf8(Path::ExecutableDir()).parent_path() / "Funke-ScriptCore" / "Funke-ScriptCore.dll";
	}

	std::string RefsField(uint32_t handle, std::string_view name)
	{
		const char* json = ScriptEngine::GetCallbacks().GetScriptFields(static_cast<int32_t>(handle));
		Json::Value fields;
		REQUIRE(json);
		REQUIRE(Json::TryParse(json, fields));
		REQUIRE(fields.IsArray());
		for (const Json::Value& field : fields.GetArray()) {
			const Json::Value* fieldName = field.FindMember("name");
			const Json::Value* value = field.FindMember("value");
			if (fieldName && value && fieldName->AsStringOr() == name) return value->AsStringOr();
		}
		FAIL("field missing: " << name);
		return {};
	}

	uint32_t ScriptHandle(Scene& scene, EntityHandle entity, const std::string& className)
	{
		for (const ScriptInstance& instance : scene.GetComponent<ScriptComponent>(entity).Scripts)
			if (ScriptEngine::ManagedTypeNamesMatch(instance.GetClassName(), className)) return instance.GetGCHandle();
		return 0;
	}
}

TEST_CASE("Serialized script references resolve on scene load whichever entity comes first"
	* doctest::skip(std::getenv("FUNKE_TEST_MANAGED_RELOAD") == nullptr)) {
	struct RefsApplication : Application {
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Headless();
			config.EnablePhysics2D = config.EnableAudio = config.EnablePackageHost = false;
			config.EnableScripting = true;
			return config;
		}
		void ConfigureScenes() override {
			SceneManager::RegisterScene("Managed script references").WithoutDefaultCamera2D().SetAsStartupScene();
		}
	} app;
	REQUIRE(app.BeginRun());
	struct Finish {
		Application& App;
		~Finish() { Application::SetIsPlaying(false); App.FinishRunCycle(); }
	} finish{ app };

	const fs::path core = ResolveRefsScriptCore();
	INFO("Funke-ScriptCore: " << Path::ToUtf8(core));
	REQUIRE(fs::is_regular_file(core));
	if (!ScriptEngine::IsInitialized()) ScriptEngine::LoadCoreAssembly(Path::ToUtf8(core));
	REQUIRE(ScriptEngine::IsInitialized());

	const fs::path fixture = fs::path(__FILE__).parent_path().parent_path().parent_path() / "Fixtures/ManagedScriptRefs";
	const fs::path directory = fs::temp_directory_path()
		/ ("FunkeScriptRefs" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	struct Cleanup {
		fs::path Directory;
		~Cleanup() { std::error_code error; fs::remove_all(Directory, error); }
	} cleanup{ directory };
	fs::create_directories(directory);
	for (const char* file : { "ScriptRefsProbe.csproj", "ScriptRefs.cs" }) fs::copy_file(fixture / file, directory / file);
	const auto result = Process::Run({ "dotnet", "build", Path::ToUtf8(directory / "ScriptRefsProbe.csproj"), "-c", "Release",
		"--nologo", "-v", "q", "-p:FunkeScriptCore=" + Path::ToUtf8(core), "-o", Path::ToUtf8(directory / "out") },
		directory, std::chrono::minutes(3));
	INFO(result.Output);
	REQUIRE(result.Succeeded());
	REQUIRE(ScriptEngine::LoadUserAssembly(Path::ToUtf8(directory / "out" / "ScriptRefsProbe.dll")));

	auto scene = SceneManager::GetActiveScene();
	REQUIRE(scene);
	Application::SetIsPlaying(true);

	auto addScript = [&](const char* className) {
		Entity entity = scene->CreateEntity();
		entity.GetOrAddComponent<Transform2DComponent>();
		REQUIRE(entity.AddComponent<ScriptComponent>().AddScript(className, ScriptType::Managed));
		return entity.GetHandle();
	};
	// Saved fields as a scene file stores them: "<target entity id>:<script class>".
	auto link = [&](EntityHandle holder, EntityHandle target, int id) {
		scene->GetComponent<ScriptComponent>(target).PendingFieldValues["RefTarget.Id"] = std::to_string(id);
		scene->GetComponent<ScriptComponent>(holder).PendingFieldValues["RefHolder.Target"] =
			std::to_string(scene->GetEntityPersistentID(target)) + ":RefTarget";
	};

	// Both orders, so one pair has the holder visited before its target however the scene iterates.
	const EntityHandle holderFirst = addScript("RefHolder");
	const EntityHandle targetAfter = addScript("RefTarget");
	const EntityHandle targetFirst = addScript("RefTarget");
	const EntityHandle holderAfter = addScript("RefHolder");
	link(holderFirst, targetAfter, 5);
	link(holderAfter, targetFirst, 6);

	// A second ScriptSystem on a running scene only wakes that scene's scripts (the scene-load path).
	ScriptSystem scripts;
	scripts.Awake(*scene);

	for (auto [holder, target, id] : { std::tuple{ holderFirst, targetAfter, 5 }, std::tuple{ holderAfter, targetFirst, 6 } }) {
		CAPTURE(id);
		const uint32_t holderHandle = ScriptHandle(*scene, holder, "RefHolder");
		REQUIRE(holderHandle != 0);
		REQUIRE(ScriptHandle(*scene, target, "RefTarget") != 0);
		// Listed for the Inspector and saved in the canonical identity form, so an editor save keeps the reference.
		CHECK(RefsField(holderHandle, "Target") == std::to_string(scene->GetEntityPersistentID(target)) + ":type:RefTarget");
		// Every field is applied before any OnAwake: the holder already sees the target's saved Id.
		CHECK(RefsField(holderHandle, "SawTargetInAwake") == "true");
		CHECK(RefsField(holderHandle, "TargetIdInAwake") == std::to_string(id));
	}
	scripts.OnDestroy(*scene);
}
