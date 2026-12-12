#include <doctest/doctest.h>
#include "Components/General/Transform2DComponent.hpp"
#include "Core/Application.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Utils/Process.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

// EDT-012: the native drain → teardown → recreate sequence of a managed assembly swap in the real host
// (hostfxr/CoreCLR, ScriptEngine, ScriptSystem, a loaded scene). Opt-in because it starts .NET and runs dotnet build:
//   $env:FUNKE_TEST_MANAGED_RELOAD = "1"   (or the path of a Funke-ScriptCore.dll)
//   scripts\dev\Test.ps1 -Suite Engine -Filter "*assembly swap*"
namespace {
	using namespace Funke;
	namespace fs = std::filesystem;

	constexpr const char* k_Probe = "SwapProbe";

	struct ProbeState {
		EntityHandle Entity = entt::null;
		uint32_t Handle = 0;
		float Starts = 0.0f;
		float Destroys = 0.0f;
		float Variant = 0.0f;
	};

	fs::path ResolveScriptCore()
	{
		const char* requested = std::getenv("FUNKE_TEST_MANAGED_RELOAD");
		if (requested && std::string_view(requested) != "1") return Path::FromUtf8(requested);
		return Path::FromUtf8(Path::ExecutableDir()).parent_path() / "Funke-ScriptCore" / "Funke-ScriptCore.dll";
	}

	std::string FieldsJson(uint32_t handle)
	{
		const char* json = ScriptEngine::GetCallbacks().GetScriptFields(static_cast<int32_t>(handle));
		return json ? json : "";
	}

	bool IsLive(uint32_t handle) { return handle != 0 && FieldsJson(handle) != "[]"; }

	// EDT-036: the restore contract of the C# component SwapData, built from the managed "layout:" description.
	uint32_t SwapDataContract()
	{
		const auto* info = SceneManager::GetComponentRegistry().FindBySerializedName("type:SwapData");
		REQUIRE(info);
		CHECK(info->restoreContract.Unsupported.empty());
		return info->restoreContract.Version;
	}

	std::string Field(uint32_t handle, std::string_view name)
	{
		Json::Value fields;
		REQUIRE(Json::TryParse(FieldsJson(handle), fields));
		REQUIRE(fields.IsArray());
		for (const Json::Value& field : fields.GetArray()) {
			const Json::Value* fieldName = field.FindMember("name");
			const Json::Value* value = field.FindMember("value");
			if (fieldName && value && fieldName->AsStringOr() == name) return value->AsStringOr();
		}
		FAIL("field missing: " << name);
		return {};
	}

	void SetField(uint32_t handle, const char* name, const char* value)
	{
		ScriptEngine::GetCallbacks().SetScriptField(static_cast<int32_t>(handle), name, value);
	}

	std::vector<ProbeState> Snapshot(Scene& scene)
	{
		std::vector<ProbeState> probes;
		for (auto [entity, scripts] : scene.GetRegistry().view<ScriptComponent>().each()) {
			for (const ScriptInstance& instance : scripts.Scripts) {
				// The first reload migrates the attachment to its canonical "type:" identity.
				if (!ScriptEngine::ManagedTypeNamesMatch(instance.GetClassName(), k_Probe)) continue;
				const auto& transform = scene.GetComponent<Transform2DComponent>(entity);
				probes.push_back({ entity, instance.GetGCHandle(), transform.Position.x, transform.Position.y, transform.Scale.x });
			}
		}
		std::sort(probes.begin(), probes.end(), [](const ProbeState& a, const ProbeState& b) { return a.Entity < b.Entity; });
		return probes;
	}

	uint32_t HandleOf(Scene& scene, EntityHandle entity)
	{
		for (const ProbeState& probe : Snapshot(scene)) if (probe.Entity == entity) return probe.Handle;
		return 0;
	}

	// A refused swap must leave every live instance untouched: same handle, no teardown, no restart.
	void RequireRetained(Scene& scene, const std::vector<ProbeState>& before)
	{
		const auto after = Snapshot(scene);
		REQUIRE(after.size() == before.size());
		for (size_t i = 0; i < after.size(); ++i) {
			CAPTURE(i);
			CHECK(after[i].Handle != 0);
			CHECK(after[i].Handle == before[i].Handle);
			CHECK(IsLive(after[i].Handle));
			CHECK(after[i].Destroys == before[i].Destroys);
			CHECK(after[i].Starts == before[i].Starts);
			CHECK(after[i].Variant == before[i].Variant);
		}
	}

	// A committed swap tears every instance down exactly once, retires every old handle and recreates
	// every script against the new assembly; OnStart runs exactly once per replacement.
	void RequireSwapped(ScriptSystem& scripts, Scene& scene, const std::vector<ProbeState>& before, bool playing, float variant)
	{
		const auto torn = Snapshot(scene);
		REQUIRE(torn.size() == before.size());
		for (size_t i = 0; i < torn.size(); ++i) {
			CAPTURE(i);
			CHECK(torn[i].Destroys == before[i].Destroys + 1.0f);
			CHECK_FALSE(IsLive(before[i].Handle));
			// Play mode recreates during the swap; Edit mode leaves the slot empty for the next update.
			if (playing) {
				CHECK(torn[i].Handle != before[i].Handle);
				CHECK(IsLive(torn[i].Handle));
			}
			else {
				CHECK(torn[i].Handle == 0);
			}
			CHECK(torn[i].Starts == before[i].Starts);
		}

		scripts.Update(scene);
		const auto after = Snapshot(scene);
		REQUIRE(after.size() == before.size());
		std::set<uint32_t> handles;
		for (size_t i = 0; i < after.size(); ++i) {
			CAPTURE(i);
			CHECK(IsLive(after[i].Handle));
			CHECK(after[i].Handle != before[i].Handle);
			CHECK(after[i].Destroys == before[i].Destroys + 1.0f);
			CHECK(after[i].Starts == before[i].Starts + 1.0f);
			CHECK(after[i].Variant == variant);
			handles.insert(after[i].Handle);
		}
		CHECK(handles.size() == after.size());
	}

	void Install(const fs::path& from, const fs::path& live)
	{
		fs::copy_file(from, live, fs::copy_options::overwrite_existing);
		fs::copy_file(fs::path(from).replace_extension(".pdb"), fs::path(live).replace_extension(".pdb"), fs::copy_options::overwrite_existing);
	}

	struct Variants {
		fs::path V1, Faulty, V3, Live;
	};

	// One swap cycle in the current mode: preflight refusal, drain refusal, retry into a faulty assembly,
	// then a fixed one. A and B are the probes created for this mode.
	void RunSwapCycle(ScriptSystem& scripts, Scene& scene, const Variants& variants, bool playing, EntityHandle a, EntityHandle b)
	{
		const char* expectedAuthored = playing ? "7" : "42";
		// Edit mode: an Inspector edit on the live instance. Play mode: a runtime change, which must not survive.
		SetField(HandleOf(scene, a), "Authored", playing ? "99" : "42");

		// 1. Preflight refuses a corrupt assembly before any teardown.
		REQUIRE(File::WriteAllText(Path::ToUtf8(variants.Live), "not a managed assembly"));
		auto before = Snapshot(scene);
		CHECK_FALSE(ScriptSystem::ReloadManagedAssemblies());
		CHECK_FALSE(ScriptEngine::GetLastAssemblyError().empty());
		CHECK_FALSE(scripts.DidLastRebuildSucceed());
		RequireRetained(scene, before);
		CHECK(ScriptEngine::HasUserAssembly());
		const std::string ticksBefore = Field(HandleOf(scene, a), "Ticks");
		scripts.Update(scene);
		CHECK(std::stoi(Field(HandleOf(scene, a), "Ticks")) == std::stoi(ticksBefore) + 1);
		RequireRetained(scene, before);

		// 2. A running script job blocks the drain; the swap is refused before teardown.
		Install(variants.Faulty, variants.Live);
		SetField(HandleOf(scene, a), "HoldJob", "true");
		scripts.Update(scene);
		before = Snapshot(scene);
		CHECK_FALSE(ScriptSystem::ReloadManagedAssemblies());
		CHECK(ScriptSystem::GetLastRebuildOutput().find("script jobs are still running") != std::string::npos);
		RequireRetained(scene, before);

		// 3. Retry once the job can finish: commits into an assembly whose OnStart throws.
		SetField(HandleOf(scene, a), "Release", "true");
		int ticks = std::stoi(Field(HandleOf(scene, a), "Ticks"));
		before = Snapshot(scene);
		REQUIRE(ScriptSystem::ReloadManagedAssemblies());
		CHECK(scripts.DidLastRebuildSucceed());
		CHECK(ScriptSystem::GetLastRebuildOutput().empty());
		RequireSwapped(scripts, scene, before, playing, 2.0f);
		CHECK(Field(HandleOf(scene, a), "Authored") == expectedAuthored);
		CHECK(Field(HandleOf(scene, b), "Authored") == (playing ? "7" : "0"));
		// Edit mode keeps the live field values; Play restores IHotReloadState only after a successful OnStart.
		CHECK(std::stoi(Field(HandleOf(scene, a), "Ticks")) == (playing ? 1 : ticks + 1));

		// 4. Swap to the fixed assembly: the faulty OnDestroy still tears down exactly once.
		const uint32_t previousContract = SwapDataContract();
		Install(variants.V3, variants.Live);
		scripts.Update(scene);
		ticks = std::stoi(Field(HandleOf(scene, a), "Ticks"));
		before = Snapshot(scene);
		REQUIRE(ScriptSystem::ReloadManagedAssemblies());
		CHECK(scripts.DidLastRebuildSucceed());
		RequireSwapped(scripts, scene, before, playing, 3.0f);
		// V3 swaps SwapData's fields at the same size: the fingerprint must notice.
		CHECK(SwapDataContract() != 0);
		CHECK(SwapDataContract() != previousContract);
		CHECK(Field(HandleOf(scene, a), "Authored") == expectedAuthored);
		CHECK(std::stoi(Field(HandleOf(scene, a), "Ticks")) == ticks + 1);
	}
}

TEST_CASE("Managed assembly swap drains, tears down once and recreates in the real host"
	* doctest::skip(std::getenv("FUNKE_TEST_MANAGED_RELOAD") == nullptr)) {
	struct SwapApplication : Application {
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Headless();
			config.EnablePhysics2D = config.EnableAudio = config.EnablePackageHost = false;
			// Scripting stays on: the scene needs its ScriptSystem, as in a game or the editor.
			config.EnableScripting = true;
			return config;
		}
		void ConfigureScenes() override {
			SceneManager::RegisterScene("Managed assembly swap").WithoutDefaultCamera2D().SetAsStartupScene();
		}
	} app;
	REQUIRE(app.BeginRun());
	struct Finish {
		Application& App;
		~Finish() { Application::SetIsPlaying(false); App.FinishRunCycle(); }
	} finish{ app };

	const fs::path core = ResolveScriptCore();
	INFO("Funke-ScriptCore: " << Path::ToUtf8(core));
	REQUIRE(fs::is_regular_file(core));
	// The scene's ScriptSystem::Awake normally boots the runtime from the build output already.
	if (!ScriptEngine::IsInitialized()) ScriptEngine::LoadCoreAssembly(Path::ToUtf8(core));
	REQUIRE(ScriptEngine::IsInitialized());

	const fs::path fixture = fs::path(__FILE__).parent_path().parent_path().parent_path() / "Fixtures/ManagedAssemblySwap";
	const fs::path directory = fs::temp_directory_path()
		/ ("FunkeAssemblySwap" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	struct Cleanup {
		fs::path Directory;
		~Cleanup() { std::error_code error; fs::remove_all(Directory, error); }
	} cleanup{ directory };
	fs::create_directories(directory / "live");
	for (const char* file : { "AssemblySwapProbe.csproj", "SwapProbe.cs" }) fs::copy_file(fixture / file, directory / file);

	auto build = [&](const char* variant) {
		const fs::path output = directory / "out" / variant;
		const auto result = Process::Run({ "dotnet", "build", Path::ToUtf8(directory / "AssemblySwapProbe.csproj"), "-c", "Release",
			"--nologo", "-v", "q", std::string("-p:SwapVariant=") + variant, "-p:FunkeScriptCore=" + Path::ToUtf8(core),
			"-o", Path::ToUtf8(output) }, directory, std::chrono::minutes(3));
		INFO(result.Output);
		REQUIRE(result.Succeeded());
		return output / "AssemblySwapProbe.dll";
	};
	Variants variants{ build("V1"), build("FAULTY"), build("V3"), directory / "live" / "AssemblySwapProbe.dll" };

	Install(variants.V1, variants.Live);
	REQUIRE(ScriptEngine::LoadUserAssembly(Path::ToUtf8(variants.Live)));
	auto scene = SceneManager::GetActiveScene();
	REQUIRE(scene);
	REQUIRE(scene->IsSystemEnabled<ScriptSystem>());
	ScriptSystem scripts;
	// A headless application starts in Play; the first cycle runs as in the editor's Edit mode.
	Application::SetIsPlaying(false);

	auto addProbe = [&](const char* authored) {
		Entity entity = scene->CreateEntity();
		entity.GetOrAddComponent<Transform2DComponent>();
		auto& component = entity.AddComponent<ScriptComponent>();
		REQUIRE(component.AddScript(k_Probe, ScriptType::Managed));
		if (authored) component.PendingFieldValues[std::string(k_Probe) + ".Authored"] = authored;
		return entity.GetHandle();
	};

	const EntityHandle editA = addProbe(nullptr), editB = addProbe(nullptr);
	for (int i = 0; i < 3; ++i) scripts.Update(*scene);
	for (const ProbeState& probe : Snapshot(*scene)) {
		CHECK(probe.Starts == 1.0f);
		CHECK(probe.Variant == 1.0f);
	}
	RunSwapCycle(scripts, *scene, variants, false, editA, editB);

	// Play mode on the same scene: back to V1 (another committed swap), then the same cycle.
	Application::SetIsPlaying(true);
	Install(variants.V1, variants.Live);
	auto before = Snapshot(*scene);
	REQUIRE(ScriptSystem::ReloadManagedAssemblies());
	RequireSwapped(scripts, *scene, before, true, 1.0f);
	const EntityHandle playA = addProbe("7"), playB = addProbe("7");
	for (int i = 0; i < 3; ++i) scripts.Update(*scene);
	CHECK(Field(HandleOf(*scene, playA), "Authored") == "7");
	RunSwapCycle(scripts, *scene, variants, true, playA, playB);
	Application::SetIsPlaying(false);
	scripts.OnDestroy(*scene);
}
