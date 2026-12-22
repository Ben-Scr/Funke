#include <doctest/doctest.h>

#include "Core/Application.hpp"
#include "Core/EngineModules.hpp"
#include "Core/Time.hpp"
#include "Core/Version.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/SplashAssetResolve.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <limits>
#include <stdexcept>

using namespace Funke;

namespace {
	class TimeTestApplication final : public Application {};
}

TEST_CASE("FunkeProject threading settings round-trip and validate project JSON") {
	namespace fs = std::filesystem;
	const fs::path root = fs::temp_directory_path() / ("FunkeThreading_"
		+ std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	fs::create_directories(root / "Assets");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{ root };
	const std::string projectFile = (root / "project.json").string();
	FunkeProject project;
	project.Name = "Threading";
	project.RootDirectory = root.string();
	project.ProjectFilePath = projectFile;
	std::string error;
	FunkeProject loaded;

	SUBCASE("every worker mode and workload flag survives saving") {
		for (int count : { -1, 0, 1, 4, 32 }) {
			for (bool enabled : { false, true }) {
				project.Threading.WorkerCount = count;
				project.Threading.Physics3DWorkerCount = count;
				project.Threading.ParallelParticles = enabled;
				project.Threading.ParallelSkeletalPoses = enabled;
				project.Threading.ParallelRendering2D = enabled;
				project.Threading.ParallelRendering3D = enabled;
				project.Threading.ParallelPhysics2D = enabled;
				REQUIRE(project.Save());
				REQUIRE_MESSAGE(FunkeProject::TryLoad(root.string(), loaded, &error, false), error);
				CHECK(loaded.Threading == project.Threading);
			}
		}
	}
	SUBCASE("old projects and partial objects keep automatic defaults") {
		for (const char* fields : { "", ",\"threading\":{}", ",\"threading\":{\"parallelParticles\":false}" }) {
			REQUIRE(File::WriteAllText(projectFile, std::string("{\"name\":\"Threading\"") + fields + "}"));
			REQUIRE_MESSAGE(FunkeProject::TryLoad(root.string(), loaded, &error, false), error);
			CHECK(loaded.Threading.WorkerCount == -1);
			CHECK(loaded.Threading.Physics3DWorkerCount == -1);
			CHECK(loaded.Threading.ParallelSkeletalPoses);
			CHECK(loaded.Threading.ParallelRendering2D);
			CHECK(loaded.Threading.ParallelRendering3D);
			CHECK(loaded.Threading.ParallelPhysics2D);
		}
	}
	SUBCASE("counts are clamped safely and unknown settings survive edits") {
		REQUIRE(File::WriteAllText(projectFile, R"({"projectFormatVersion":4,"name":"Threading","engineVersion":"2026.1.0","modules":[],"threading":{"workerCount":1e30,"physics3DWorkerCount":-1e30,"parallelParticles":false,"futureSetting":"kept"}})"));
		REQUIRE_MESSAGE(FunkeProject::TryLoad(root.string(), loaded, &error, false), error);
		CHECK(loaded.Threading.WorkerCount == 32);
		CHECK(loaded.Threading.Physics3DWorkerCount == -1);
		loaded.Threading.ParallelParticles = true;
		REQUIRE(loaded.Save());
		Json::Value saved;
		REQUIRE(Json::TryParse(File::ReadAllText(projectFile), saved));
		const auto* threading = saved.FindMember("threading");
		REQUIRE(threading);
		REQUIRE(threading->FindMember("futureSetting"));
		CHECK(threading->FindMember("futureSetting")->AsStringOr() == "kept");
		CHECK(threading->FindMember("parallelParticles")->AsBoolOr(false));
	}
	SUBCASE("malformed settings are rejected without changing the file") {
		for (const char* invalid : { "[]", "null", R"({"workerCount":"4"})", R"({"workerCount":1.5})",
			R"({"physics3DWorkerCount":false})", R"({"parallelParticles":1})", R"({"parallelSkeletalPoses":"false"})",
			R"({"parallelRendering2D":null})", R"({"parallelRendering3D":[]})", R"({"parallelPhysics2D":0})" }) {
			const std::string source = std::string("{\"name\":\"Threading\",\"threading\":") + invalid + "}";
			REQUIRE(File::WriteAllText(projectFile, source));
			CHECK_FALSE(FunkeProject::TryLoad(root.string(), loaded, &error, false));
			CHECK(error.find("threading") != std::string::npos);
			CHECK(File::ReadAllText(projectFile) == source);
		}
	}
}

TEST_CASE("Threading settings resolve separate physics workers and workload flags") {
	ThreadingSettings settings;
	CHECK(settings.GetParallelWorkloads() == k_AllParallelWorkloads);
	CHECK(settings.ResolvePhysics3DWorkers(0) == 1);
	CHECK(settings.ResolvePhysics3DWorkers(4) == 3);
	CHECK(settings.ResolvePhysics3DWorkers(128) == 8);
	settings.Physics3DWorkerCount = 0;
	CHECK(settings.ResolvePhysics3DWorkers(128) == 0);
	settings.Physics3DWorkerCount = 32;
	CHECK(settings.ResolvePhysics3DWorkers(2) == 32);
	settings.WorkerCount = -100;
	settings.Physics3DWorkerCount = 100;
	settings.Clamp();
	CHECK(settings.WorkerCount == -1);
	CHECK(settings.Physics3DWorkerCount == 32);
}

// project.json round-trip for the default physics-world Hz setting. Mirrors the
// write-if-non-default serialization contract: a non-default value survives
// Save() -> Load(), the default is omitted and reconstructed, and the load-time
// clamp keeps out-of-range input inside Time::SetFixedDeltaTime's [1, 240] Hz range.
TEST_CASE("FunkeProject round-trips physics tick rate through project.json") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("FunkePhysicsTickRT_" + std::to_string(suffix));
	fs::create_directories(root / "Assets");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code ec; fs::remove_all(Root, ec); }
	} cleanup{ root };

	auto makeProject = [&](const char* name) {
		FunkeProject p;
		p.Name = name;
		p.RootDirectory = root.string();
		p.ProjectFilePath = Path::Combine(root.string(), "project.json");
		return p;
	};

	SUBCASE("non-default value survives a round-trip") {
		FunkeProject p = makeProject("Physics RT");
		p.PhysicsTickRate = 120;
		REQUIRE(p.Save());

		FunkeProject loaded = FunkeProject::Load(root.string());
		CHECK(loaded.PhysicsTickRate == 120);
	}

	SUBCASE("default is omitted and reconstructed") {
		FunkeProject p = makeProject("Physics Defaults");
		// Leave PhysicsTickRate = 50 (default).
		REQUIRE(p.Save());

		FunkeProject loaded = FunkeProject::Load(root.string());
		CHECK(loaded.PhysicsTickRate == 50);
	}

	SUBCASE("out-of-range value is clamped on load") {
		FunkeProject p = makeProject("Physics Clamp");
		p.PhysicsTickRate = 100000; // absurd; loader clamps to the [1, 240] Hz range
		REQUIRE(p.Save());

		FunkeProject loaded = FunkeProject::Load(root.string());
		CHECK(loaded.PhysicsTickRate == FunkeProject::k_MaxPhysicsHz);
	}
}

// Guards the apply path itself, not just serialization: the Hz the panel/startup
// push into Time must round-trip to the expected fixed timestep. The Hz bounds are
// chosen to land exactly on Time::SetFixedDeltaTime's [1/240, 1]s clamp endpoints, so
// this also locks the FunkeProject bounds and the Time clamp together.
TEST_CASE("PhysicsTickRate maps to the fixed timestep Time actually uses") {
	auto fixedStepFor = [](int hz) {
		FunkeProject p;
		p.PhysicsTickRate = hz;
		TimeTestApplication application;
		Time::SetFixedDeltaTime(p.GetFixedDeltaTimeSeconds());
		return Time::GetFixedDeltaTime();
	};

	CHECK(fixedStepFor(50) == doctest::Approx(1.0f / 50.0f));
	CHECK(fixedStepFor(60) == doctest::Approx(1.0f / 60.0f));
	// Endpoints sit on Time's clamp bounds, so they pass through unchanged.
	CHECK(fixedStepFor(FunkeProject::k_MaxPhysicsHz) == doctest::Approx(1.0f / 240.0f));
	CHECK(fixedStepFor(FunkeProject::k_MinPhysicsHz) == doctest::Approx(1.0f));
}

TEST_CASE("Time::SetTimeScale clamps to [0, 100]") {
	TimeTestApplication application;

	Time::SetTimeScale(2.5f);
	CHECK(Time::GetTimeScale() == doctest::Approx(2.5f));
	Time::SetTimeScale(-3.0f);
	CHECK(Time::GetTimeScale() == 0.0f);
	Time::SetTimeScale(1.0e9f);
	CHECK(Time::GetTimeScale() == doctest::Approx(100.0f));
	Time::SetTimeScale(std::numeric_limits<float>::infinity());
	CHECK(Time::GetTimeScale() == doctest::Approx(100.0f));
	Time::SetTimeScale(std::numeric_limits<float>::quiet_NaN());
	CHECK(Time::GetTimeScale() == 0.0f);
}

TEST_CASE("FunkeProject round-trips build display settings through project.json") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("FunkeDisplayRT_" + std::to_string(suffix));
	fs::create_directories(root / "Assets");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{ root };

	FunkeProject project;
	project.Name = "Display RT";
	project.RootDirectory = root.string();
	project.ProjectFilePath = Path::Combine(root.string(), "project.json");
	project.BuildWidth = 3440;
	project.BuildHeight = 1440;
	project.BuildVsync = false;
	REQUIRE(project.Save());

	const FunkeProject loaded = FunkeProject::Load(root.string());
	CHECK(loaded.BuildWidth == 3440);
	CHECK(loaded.BuildHeight == 1440);
	CHECK_FALSE(loaded.BuildVsync);
	CHECK(loaded.GameViewVsync);

	project.BuildVsync = true;
	project.GameViewVsync = false;
	REQUIRE(project.Save());
	const FunkeProject updated = FunkeProject::Load(root.string());
	CHECK(updated.BuildVsync);
	CHECK_FALSE(updated.GameViewVsync);
}

TEST_CASE("FunkeProject persists the Editor View 3D toggle only once it was set") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("FunkeEditorView3DRT_" + std::to_string(suffix));
	fs::create_directories(root / "Assets");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{ root };

	FunkeProject project;
	project.Name = "Editor View RT";
	project.RootDirectory = root.string();
	project.ProjectFilePath = Path::Combine(root.string(), "project.json");
	REQUIRE(project.Save());
	CHECK_FALSE(FunkeProject::Load(root.string()).EditorView3D.has_value());

	for (bool value : { true, false }) {
		project.EditorView3D = value;
		REQUIRE(project.Save());
		const FunkeProject loaded = FunkeProject::Load(root.string());
		REQUIRE(loaded.EditorView3D.has_value());
		CHECK(*loaded.EditorView3D == value);
	}
}

TEST_CASE("Custom aspect ratios round-trip and keep selections by id") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("FunkeAspects_" + std::to_string(suffix));
	fs::create_directories(root / "Assets");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{ root };
	const std::string file = Path::Combine(root.string(), "project.json");

	FunkeProject project;
	project.Name = "Aspects";
	project.RootDirectory = root.string();
	project.ProjectFilePath = file;
	REQUIRE(project.Save());
	CHECK(File::ReadAllText(file).find("customAspects") == std::string::npos);
	CHECK(FunkeProject::Load(root.string()).GameViewAspect == "16:9");

	const std::string id = project.AddCustomAspect("Landscape", 1080, 2400).Id;
	project.AddCustomAspect("Tablet", 3, 4);
	project.GameViewAspect = project.BuildAspect = id;
	REQUIRE(project.Save());
	FunkeProject loaded = FunkeProject::Load(root.string());
	CHECK(loaded.CustomAspects == project.CustomAspects);
	CHECK(loaded.ResolveAspect(loaded.BuildAspect) == doctest::Approx(.45f));
	CHECK(GetAspectRatioChoices(loaded.CustomAspects)[k_AspectRatioPresets.size()].Name == "Landscape (1080:2400)");

	loaded.CustomAspects[0].Name = "Pixel 9a";
	REQUIRE(loaded.Save());
	loaded = FunkeProject::Load(root.string());
	CHECK(loaded.GameViewAspect == id);
	CHECK(loaded.ResolveAspect(id) == doctest::Approx(.45f));

	REQUIRE(loaded.RemoveCustomAspect(loaded.CustomAspects[0].Id));
	CHECK(loaded.GameViewAspect == "Free Aspect");
	CHECK(loaded.BuildAspect == "Free Aspect");
	CHECK_FALSE(loaded.RemoveCustomAspect(id));
	REQUIRE(loaded.RemoveCustomAspect(loaded.CustomAspects[0].Id));
	REQUIRE(loaded.Save());
	CHECK(File::ReadAllText(file).find("customAspects") == std::string::npos);

	// Hand-edited files: broken entries and stale selections fall back instead of failing the load.
	REQUIRE(File::WriteAllText(file, R"({"name":"Aspects","gameViewAspect":"custom:gone","buildAspect":"custom:gone","customAspects":[
		{"id":"16:9","name":"Taken","width":1,"height":1},{"id":"a","name":"Flat","width":10,"height":0},{"id":"b","name":"Two\nlines","width":2,"height":1},{"id":"b","width":3,"height":1},7]})"));
	std::string error;
	REQUIRE_MESSAGE(FunkeProject::TryLoad(root.string(), loaded, &error, false), error);
	REQUIRE(loaded.CustomAspects.size() == 1);
	CHECK(loaded.CustomAspects[0].Name == "Two lines");
	CHECK(loaded.GameViewAspect == "Free Aspect");
	CHECK(loaded.BuildAspect == "Free Aspect");
}

TEST_CASE("Custom aspect text needs a size in whole numbers") {
	const auto parse = [](std::string_view text) { return FunkeProject::ParseCustomAspect(text); };
	REQUIRE(parse("Pixel 9a 1080x2400"));
	CHECK(*parse("Pixel 9a 1080x2400") == CustomAspectRatio{ {}, "Pixel 9a", 1080, 2400 });
	CHECK(*parse("  Phone 20 : 9 ") == CustomAspectRatio{ {}, "Phone", 20, 9 });
	CHECK(*parse("3 \xC3\x97 2") == CustomAspectRatio{ {}, "", 3, 2 });
	for (const char* bad : { "", "Phone", "1080", "x2400", "Phone 19.5:9", "Phone 0:9", "Phone 9:0", "Phone 99999:9", "Phone 1:999999" }) {
		CAPTURE(bad);
		CHECK_FALSE(parse(bad));
	}
}

TEST_CASE("UI scale modes map the reference resolution onto any aspect ratio") {
	FunkeProject project;
	project.UIReferenceWidth = 1920;
	project.UIReferenceHeight = 1080;

	SUBCASE("Fit keeps the whole reference visible on a wide phone and a tall window") {
		project.UIScaling = FunkeProject::UIScaleMode::Fit;
		CHECK(project.ComputeUIScale(2424.0f, 1080.0f) == doctest::Approx(1.0f));
		CHECK(project.ComputeUIScale(960.0f, 1080.0f) == doctest::Approx(0.5f));
		CHECK(1080.0f * project.ComputeUIScale(2424.0f, 1080.0f) <= 1080.0f + 0.01f);
	}

	SUBCASE("Fill covers the screen") {
		project.UIScaling = FunkeProject::UIScaleMode::Fill;
		CHECK(project.ComputeUIScale(2424.0f, 1080.0f) == doctest::Approx(2424.0f / 1920.0f));
	}

	SUBCASE("Match blends width and height in log space") {
		project.UIScaling = FunkeProject::UIScaleMode::MatchWidthOrHeight;
		project.UIScaleMatch = 0.0f;
		CHECK(project.ComputeUIScale(3840.0f, 1080.0f) == doctest::Approx(2.0f));
		project.UIScaleMatch = 1.0f;
		CHECK(project.ComputeUIScale(3840.0f, 1080.0f) == doctest::Approx(1.0f));
		project.UIScaleMatch = 0.5f;
		CHECK(project.ComputeUIScale(3840.0f, 1080.0f) == doctest::Approx(std::sqrt(2.0f)));
	}

	SUBCASE("A zero-sized surface falls back to 1") {
		project.UIScaling = FunkeProject::UIScaleMode::Fit;
		CHECK(project.ComputeUIScale(0.0f, 1080.0f) == doctest::Approx(1.0f));
	}
}

TEST_CASE("FunkeProject round-trips the UI scale mode through project.json") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("FunkeUIScaleRT_" + std::to_string(suffix));
	fs::create_directories(root / "Assets");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{ root };

	FunkeProject project;
	project.Name = "UI Scale RT";
	project.RootDirectory = root.string();
	project.ProjectFilePath = Path::Combine(root.string(), "project.json");
	project.UIScaling = FunkeProject::UIScaleMode::Fit;
	REQUIRE(project.Save());
	CHECK(FunkeProject::Load(root.string()).UIScaling == FunkeProject::UIScaleMode::Fit);

	for (FunkeProject::UIScaleMode mode : { FunkeProject::UIScaleMode::MatchWidthOrHeight,
			FunkeProject::UIScaleMode::Fit, FunkeProject::UIScaleMode::Fill }) {
		CHECK(FunkeProject::UIScaleModeFromString(FunkeProject::UIScaleModeToString(mode)) == mode);
	}
	CHECK(FunkeProject::UIScaleModeFromString("Stretch") == FunkeProject::UIScaleMode::MatchWidthOrHeight);
}

TEST_CASE("FunkeProject rejects unreadable and newer project formats") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("FunkeProjectReject_" + std::to_string(suffix));
	fs::create_directories(root / "Assets");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{ root };

	const fs::path projectFile = root / "project.json";
	FunkeProject loaded;
	loaded.Name = "unchanged";
	std::string error;

	REQUIRE(File::WriteAllText(projectFile.string(), "{ invalid json"));
	CHECK_FALSE(FunkeProject::TryLoad(root.string(), loaded, &error));
	CHECK_FALSE(error.empty());
	CHECK(loaded.Name == "unchanged");
	REQUIRE(File::WriteAllText(projectFile.string(),
		"{\"projectFormatVersion\":1,\"name\":42}"));
	CHECK_FALSE(FunkeProject::TryLoad(root.string(), loaded, &error));
	CHECK(error.find("name") != std::string::npos);
	REQUIRE(File::WriteAllText(projectFile.string(),
		"{\"projectFormatVersion\":1,\"name\":\"Invalid\",\"engineVersion\":\"old\","
		"\"graphics\":{\"renderScale\":\"fast\"}}"));
	CHECK_FALSE(FunkeProject::TryLoad(root.string(), loaded, &error));
	CHECK(error.find("graphics.renderScale") != std::string::npos);
	REQUIRE(File::WriteAllText(projectFile.string(),
		"{\"projectFormatVersion\":1,\"name\":\"Invalid\",\"engineVersion\":\"old\","
		"\"buildVsync\":\"false\"}"));
	CHECK_FALSE(FunkeProject::TryLoad(root.string(), loaded, &error));
	CHECK(error.find("buildVsync") != std::string::npos);

	const std::string newerJson =
		"{\"projectFormatVersion\":"
		+ std::to_string(FunkeProject::k_CurrentProjectFormatVersion + 1)
		+ ",\"name\":\"Future\"}";
	REQUIRE(File::WriteAllText(projectFile.string(), newerJson));
	CHECK_FALSE(FunkeProject::TryLoad(root.string(), loaded, &error));
	CHECK(error.find("newer") != std::string::npos);
	CHECK_THROWS_AS(FunkeProject::Load(root.string()), std::runtime_error);
	CHECK(File::ReadAllText(projectFile.string()) == newerJson);
}

TEST_CASE("Custom defines are bounded identifier names at project load and save") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("FunkeCustomDefineValidation_" + std::to_string(suffix));
	fs::create_directories(root / "Assets");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{ root };

	CHECK(FunkeProject::IsValidCustomDefine("FEATURE"));
	CHECK(FunkeProject::IsValidCustomDefine("_FEATURE_2"));
	CHECK_FALSE(FunkeProject::IsValidCustomDefine("2FEATURE"));
	CHECK_FALSE(FunkeProject::IsValidCustomDefine("FEATURE=1"));
	CHECK_FALSE(FunkeProject::IsValidCustomDefine("FEATURE-NAME"));
	CHECK_FALSE(FunkeProject::IsValidCustomDefine(std::string(FunkeProject::k_MaxCustomDefineLength + 1, 'A')));

	const std::string projectFile = Path::ToUtf8(root / "project.json");
	auto projectJson = [](const std::vector<std::string>& defines) {
		Json::Value data = Json::Value::MakeObject();
		data.AddMember("projectFormatVersion", FunkeProject::k_CurrentProjectFormatVersion);
		data.AddMember("name", "CustomDefineValidation");
		data.AddMember("engineVersion", FNK_VERSION);
		Json::Value modules = Json::Value::MakeArray();
		data.AddMember("modules", std::move(modules));
		Json::Value values = Json::Value::MakeArray();
		for (const std::string& define : defines) values.Append(Json::Value(define));
		data.AddMember("customDefines", std::move(values));
		return Json::Stringify(data);
	};

	const std::vector<std::string> attacks = {
		R"(SAFE</DefineConstants><Target Name="Injected"><Exec Command="calc"/></Target><PropertyGroup><DefineConstants>SAFE)",
		"SAFE)\nexecute_process(COMMAND calc)\n#",
		"SAFE;SECOND",
		"SAFE&SECOND",
		"SAFE\rSECOND",
		"SAFE\nSECOND",
		""
	};
	for (const std::string& attack : attacks) {
		CAPTURE(attack);
		const std::string source = projectJson({ attack });
		REQUIRE(File::WriteAllText(projectFile, source));
		FunkeProject loaded;
		loaded.Name = "unchanged";
		std::string error;
		CHECK_FALSE(FunkeProject::TryLoad(Path::ToUtf8(root), loaded, &error, false));
		CHECK(error.find("customDefines") != std::string::npos);
		CHECK(loaded.Name == "unchanged");
		CHECK(File::ReadAllText(projectFile) == source);
	}

	std::vector<std::string> tooMany(FunkeProject::k_MaxCustomDefines + 1, "FEATURE");
	REQUIRE(File::WriteAllText(projectFile, projectJson(tooMany)));
	FunkeProject loaded;
	std::string error;
	CHECK_FALSE(FunkeProject::TryLoad(Path::ToUtf8(root), loaded, &error, false));
	CHECK(error.find("maximum") != std::string::npos);

	REQUIRE(File::WriteAllText(projectFile, projectJson({ "FEATURE", "_FEATURE_2" })));
	REQUIRE_MESSAGE(FunkeProject::TryLoad(Path::ToUtf8(root), loaded, &error, false), error);
	CHECK(loaded.CustomDefines == std::vector<std::string>{ "FEATURE", "_FEATURE_2" });
	const std::string validSource = File::ReadAllText(projectFile);
	loaded.CustomDefines = { "SAFE)\nexecute_process(COMMAND calc)" };
	CHECK_FALSE(loaded.Save());
	CHECK(File::ReadAllText(projectFile) == validSource);
}

TEST_CASE("FunkeProject validates module IDs without enabling optional modules or rewriting invalid files") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("FunkeModuleValidation_" + std::to_string(suffix));
	fs::create_directories(root / "Assets");
	struct Cleanup {
		fs::path Root;
		std::vector<std::string> Modules;
		~Cleanup() {
			EngineModules::Configure(Modules);
			std::error_code error;
			fs::remove_all(Root, error);
		}
	} cleanup{ root, EngineModules::GetActiveIds() };
	EngineModules::Configure({});
	const std::string projectFile = Path::ToUtf8(root / "project.json");
	const std::string prefix = R"({"projectFormatVersion":4,"name":"ModuleValidation","engineVersion":"2026.1.0")";
	for (const std::string& modules : { R"("Funke.2D")", "null", "{}", "[42]", "[null]", R"(["Funke.3d"])", R"([""])" }) {
		CAPTURE(modules);
		const std::string source = prefix + ",\"modules\":" + modules + "}";
		REQUIRE(File::WriteAllText(projectFile, source));
		FunkeProject loaded;
		loaded.Name = "unchanged";
		std::string error;
		CHECK_FALSE(FunkeProject::TryLoad(Path::ToUtf8(root), loaded, &error, false));
		CHECK(loaded.Name == "unchanged");
		CHECK(File::ReadAllText(projectFile) == source);
		CHECK_FALSE(error.empty());
		if (modules == R"(["Funke.3d"])" || modules == R"([""])") {
			CHECK(error.find("Unknown engine module") != std::string::npos);
			CHECK(error.find("Funke.2D, Funke.3D") != std::string::npos);
		}
		else {
			CHECK(error.find("'modules'") != std::string::npos);
		}
	}
	for (const std::vector<std::string>& modules : { std::vector<std::string>{}, { "Funke.3D" }, { "Funke.2D", "Funke.3D" } }) {
		Json::Value data = Json::Parse(prefix + "}");
		Json::Value selection = Json::Value::MakeArray();
		for (const std::string& id : modules) selection.Append(id);
		data.AddMember("modules", std::move(selection));
		REQUIRE(File::WriteAllText(projectFile, Json::Stringify(data)));
		FunkeProject loaded;
		std::string error;
		REQUIRE_MESSAGE(FunkeProject::TryLoad(Path::ToUtf8(root), loaded, &error, false), error);
		CHECK(loaded.Modules == modules);
		REQUIRE(loaded.Save());
		FunkeProject roundTrip;
		REQUIRE(FunkeProject::TryLoad(Path::ToUtf8(root), roundTrip, &error, false));
		CHECK(roundTrip.Modules == modules);
		CHECK(EngineModules::GetActiveIds().empty());
	}
	REQUIRE(File::WriteAllText(projectFile, R"({"projectFormatVersion":1,"name":"ModuleValidation","engineVersion":"2026.1.0"})"));
	FunkeProject legacy;
	std::string error;
	REQUIRE(FunkeProject::TryLoad(Path::ToUtf8(root), legacy, &error, false));
	CHECK(legacy.HasModule("Funke.2D"));
	CHECK(legacy.HasModule("Funke.3D"));
	CHECK(EngineModules::GetActiveIds().empty());
	const std::string original = File::ReadAllText(projectFile);
	for (const std::string& invalid : { "", "Funke.3d" }) {
		legacy.Modules = { invalid };
		CHECK_FALSE(legacy.Save());
		CHECK(File::ReadAllText(projectFile) == original);
	}
}

TEST_CASE("FunkeProject rejects project names that escape derived paths") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path container = fs::temp_directory_path() / ("FunkeProjectNameReject_" + std::to_string(suffix));
	const fs::path root = container / "Project";
	fs::create_directories(root / "Assets");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{ container };

	const fs::path victim = container / "victim.csproj";
	const std::string originalVictim = "<Project><PropertyGroup /></Project>";
	REQUIRE(File::WriteAllText(victim.string(), originalVictim));
	REQUIRE(File::WriteAllText((root / "project.json").string(),
		"{\"projectFormatVersion\":1,\"name\":\"../victim\",\"engineVersion\":\"old\"}"));

	FunkeProject project;
	std::string error;
	CHECK_FALSE(FunkeProject::TryLoad(root.string(), project, &error));
	CHECK(error.find("project name") != std::string::npos);
	CHECK(File::ReadAllText(victim.string()) == originalVictim);
	CHECK_FALSE(FunkeProject::IsValidProjectName("CON.txt"));
	CHECK_FALSE(FunkeProject::IsValidProjectName("Editor."));
}

TEST_CASE("FunkeProject migrates legacy JSON with a backup and preserves unknown members") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("FunkeProjectMigration_" + std::to_string(suffix));
	fs::create_directories(root / "Assets");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{ root };

	const fs::path projectFile = root / "project.json";
	const fs::path backupFile = root / "project.json.pre-v0.bak";
	const std::string legacyJson =
		"{\"name\":\"Legacy\",\"engineVersion\":\"0.0.0-old\","
		"\"thirdPartySettings\":{\"mode\":\"kept\"},"
		"\"graphics\":{\"vendorMode\":\"kept\"}}";
	REQUIRE(File::WriteAllText(projectFile.string(), legacyJson));

	FunkeProject project;
	std::string error;
	REQUIRE(FunkeProject::TryLoad(root.string(), project, &error));
	CHECK(project.ProjectFormatVersion == FunkeProject::k_CurrentProjectFormatVersion);
	CHECK(project.EngineVersion == FNK_VERSION);
	REQUIRE(File::Exists(backupFile.string()));
	CHECK(File::ReadAllText(backupFile.string()) == legacyJson);

	project.BuildWidth = 2560;
	project.EngineVersion = "0.0.0-stale";
	REQUIRE(project.Save());
	CHECK(project.EngineVersion == FNK_VERSION);
	Json::Value saved;
	REQUIRE(Json::TryParse(File::ReadAllText(projectFile.string()), saved, &error));
	REQUIRE(saved.IsObject());
	REQUIRE(saved.FindMember("projectFormatVersion"));
	CHECK(saved.FindMember("projectFormatVersion")->AsIntOr(-1)
		== FunkeProject::k_CurrentProjectFormatVersion);
	REQUIRE(saved.FindMember("engineVersion"));
	CHECK(saved.FindMember("engineVersion")->AsStringOr() == FNK_VERSION);
	const Json::Value* thirdParty = saved.FindMember("thirdPartySettings");
	REQUIRE(thirdParty);
	REQUIRE(thirdParty->IsObject());
	REQUIRE(thirdParty->FindMember("mode"));
	CHECK(thirdParty->FindMember("mode")->AsStringOr() == "kept");
	const Json::Value* graphics = saved.FindMember("graphics");
	REQUIRE(graphics);
	REQUIRE(graphics->IsObject());
	REQUIRE(graphics->FindMember("vendorMode"));
	CHECK(graphics->FindMember("vendorMode")->AsStringOr() == "kept");
	FunkeProject reloaded;
	REQUIRE(FunkeProject::TryLoad(root.string(), reloaded, &error));
	CHECK_FALSE(File::Exists((root / "project.json.pre-v0.1.bak").string()));
}

TEST_CASE("FunkeProject can read legacy runtime data without mutating the package") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("FunkeProjectReadOnly_" + std::to_string(suffix));
	fs::create_directories(root / "Assets");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{ root };

	const fs::path projectFile = root / "project.json";
	const std::string legacyJson = "{\"name\":\"Packaged Legacy\"}";
	REQUIRE(File::WriteAllText(projectFile.string(), legacyJson));
	FunkeProject project;
	std::string error;
	REQUIRE(FunkeProject::TryLoad(root.string(), project, &error, false));
	CHECK(project.ProjectFormatVersion == 0);
	CHECK(project.BuildVsync);
	CHECK(File::ReadAllText(projectFile.string()) == legacyJson);
	CHECK_FALSE(File::Exists((root / "project.json.pre-v0.bak").string()));
}

TEST_CASE("FunkeProject migrates managed tooling metadata for net10") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("FunkeManagedTooling_" + std::to_string(suffix));
	fs::create_directories(root / "Assets");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{ root };

	const std::string originalGlobal =
		"{\"sdk\":{\"version\":\"9.0.100\",\"custom\":\"kept\"},\"customRoot\":true}";
	REQUIRE(File::WriteAllText((root / "project.json").string(),
		"{\"projectFormatVersion\":1,\"name\":\"ManagedTools\",\"engineVersion\":\"old\"}"));
	REQUIRE(File::WriteAllText((root / "ManagedTools.csproj").string(),
		"<Project Sdk=\"Microsoft.NET.Sdk\"><PropertyGroup>"
		"<TargetFramework>net10.0</TargetFramework></PropertyGroup></Project>"));
	REQUIRE(File::WriteAllText((root / "ManagedTools.sln").string(),
		"Microsoft Visual Studio Solution File, Format Version 12.00\n"
		"# Visual Studio Version 17\n"));
	REQUIRE(File::WriteAllText((root / "global.json").string(), originalGlobal));

	FunkeProject project;
	std::string error;
	REQUIRE(FunkeProject::TryLoad(root.string(), project, &error));
	CHECK(File::ReadAllText((root / "ManagedTools.sln").string())
		.find("# Visual Studio Version 18") != std::string::npos);
	CHECK(File::ReadAllText((root / "ManagedTools.csproj").string())
		.find("Packages/FunkeDefines.props") != std::string::npos);
	CHECK(File::Exists((root / "Packages" / "FunkeDefines.props").string()));
	CHECK(File::ReadAllText((root / "global.json.pre-index-net10.bak").string()) == originalGlobal);

	Json::Value global;
	REQUIRE(Json::TryParse(File::ReadAllText((root / "global.json").string()), global, &error));
	const Json::Value* sdk = global.FindMember("sdk");
	REQUIRE(sdk != nullptr);
	const Json::Value* version = sdk->FindMember("version");
	const Json::Value* rollForward = sdk->FindMember("rollForward");
	const Json::Value* allowPrerelease = sdk->FindMember("allowPrerelease");
	const Json::Value* custom = sdk->FindMember("custom");
	const Json::Value* customRoot = global.FindMember("customRoot");
	REQUIRE(version != nullptr);
	REQUIRE(rollForward != nullptr);
	REQUIRE(allowPrerelease != nullptr);
	REQUIRE(custom != nullptr);
	REQUIRE(customRoot != nullptr);
	CHECK(version->AsStringOr() == "10.0.100");
	CHECK(rollForward->AsStringOr() == "latestFeature");
	CHECK_FALSE(allowPrerelease->AsBoolOr(true));
	CHECK(custom->AsStringOr() == "kept");
	CHECK(customRoot->AsBoolOr(false));
}

TEST_CASE("FunkeProject refuses to overwrite a project upgraded on disk") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("FunkeProjectFutureSave_" + std::to_string(suffix));
	fs::create_directories(root / "Assets");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{ root };

	FunkeProject project;
	project.Name = "Future Save";
	project.RootDirectory = root.string();
	project.ProjectFilePath = (root / "project.json").string();
	REQUIRE(project.Save());

	const std::string futureJson =
		"{\"projectFormatVersion\":"
		+ std::to_string(FunkeProject::k_CurrentProjectFormatVersion + 1)
		+ ",\"name\":\"Future Save\",\"futureOnly\":true}";
	REQUIRE(File::WriteAllText(project.ProjectFilePath, futureJson));
	CHECK_FALSE(project.Save());
	CHECK(File::ReadAllText(project.ProjectFilePath) == futureJson);
}

TEST_CASE("FunkeProject scene lookup fails on duplicate basenames") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("FunkeSceneLookup_" + std::to_string(suffix));
	const fs::path assets = root / "Assets";
	fs::create_directories(assets / "One");
	fs::create_directories(assets / "Two");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{ root };

	REQUIRE(File::WriteAllText((assets / "One" / "Shared.scene").string(), "{}"));
	REQUIRE(File::WriteAllText((assets / "Two" / "shared.scene").string(), "{}"));

	FunkeProject project;
	project.AssetsDirectory = assets.string();
	project.ScenesDirectory = (assets / "Scenes").string();
	CHECK(project.GetSceneFilePath("Shared").empty());
}

// Shipped builds: unset overlays follow the build profile (Release = off), explicit values win and round-trip.
TEST_CASE("Runtime overlays default to off for Release builds unless project.json sets them") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("FunkeOverlayRT_" + std::to_string(suffix));
	fs::create_directories(root / "Assets");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code ec; fs::remove_all(Root, ec); }
	} cleanup{ root };

	FunkeProject p;
	p.Name = "Overlay RT";
	p.RootDirectory = root.string();
	p.ProjectFilePath = Path::Combine(root.string(), "project.json");

	CHECK(p.ResolveShowRuntimeStats());
	CHECK(p.ResolveShowRuntimeLogs());
	p.ActiveBuildProfile = FunkeProject::BuildProfile::Release;
	CHECK_FALSE(p.ResolveShowRuntimeStats());
	CHECK_FALSE(p.ResolveShowRuntimeLogs());

	SUBCASE("unset stays unset") {
		REQUIRE(p.Save());
		FunkeProject loaded = FunkeProject::Load(root.string());
		CHECK_FALSE(loaded.ShowRuntimeStats.has_value());
		CHECK_FALSE(loaded.ResolveShowRuntimeStats());
	}

	SUBCASE("explicit true overrides the Release default") {
		p.ShowRuntimeStats = true;
		p.ShowRuntimeLogs = false;
		REQUIRE(p.Save());
		FunkeProject loaded = FunkeProject::Load(root.string());
		CHECK(loaded.ResolveShowRuntimeStats());
		CHECK_FALSE(loaded.ResolveShowRuntimeLogs());
		loaded.ActiveBuildProfile = FunkeProject::BuildProfile::Development;
		CHECK_FALSE(loaded.ResolveShowRuntimeLogs());
	}
}

TEST_CASE("FunkeProject physics migration is versioned and read-only loading does not rewrite files") {
	namespace fs = std::filesystem;
	const fs::path root = fs::temp_directory_path() / ("FunkePhysicsMigration_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	fs::create_directories(root / "Assets");
	struct Cleanup { fs::path Root; ~Cleanup() { std::error_code ec; fs::remove_all(Root, ec); } } cleanup{ root };
	const std::string path = Path::ToUtf8(root / "project.json");
	for (const std::string modules : { "", R"(,"modules":[])" , R"(,"modules":["Funke.2D"])" , R"(,"modules":["Funke.3D"])" , R"(,"modules":["Funke.2D","Funke.3D"])" }) {
		CAPTURE(modules);
		const std::string source = R"({"projectFormatVersion":1,"name":"Legacy","engineVersion":"2026.1.0")" + modules + "}";
		REQUIRE(File::WriteAllText(path, source));
		FunkeProject loaded;
		std::string error;
		REQUIRE_MESSAGE(FunkeProject::TryLoad(Path::ToUtf8(root), loaded, &error, false), error);
		CHECK(File::ReadAllText(path) == source);
		CHECK(loaded.HasModule("Funke.Physics2D") == loaded.HasModule("Funke.2D"));
		CHECK(loaded.HasModule("Funke.Physics3D") == loaded.HasModule("Funke.3D"));
		REQUIRE_MESSAGE(FunkeProject::TryLoad(Path::ToUtf8(root), loaded, &error, true), error);
		CHECK(loaded.ProjectFormatVersion == FunkeProject::k_CurrentProjectFormatVersion);
		loaded.Modules = { "Funke.2D", "Funke.3D" };
		REQUIRE(loaded.Save());
		REQUIRE(FunkeProject::TryLoad(Path::ToUtf8(root), loaded, &error, false));
		CHECK_FALSE(loaded.HasModule("Funke.Physics2D"));
		CHECK_FALSE(loaded.HasModule("Funke.Physics3D"));
	}
}


TEST_CASE("Physics layers: names and the symmetric 64-bit matrix round-trip") {
    const auto root = std::filesystem::temp_directory_path() / ("FunkeLayers_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root / "Assets");
    struct Cleanup { std::filesystem::path Root; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(Root, ec); } } cleanup{root};
    FunkeProject project;
    project.Name = "Layer Test";
    project.RootDirectory = root.string();
    project.ProjectFilePath = (root / "project.json").string();
    auto& layers = project.PhysicsLayers;
    CHECK(layers.FindIndex("Default") == 0);
    CHECK_FALSE(layers.SetName(0, "Renamed"));
    CHECK_FALSE(layers.SetName(0, ""));
    CHECK_FALSE(layers.SetName(1, "Default"));
    CHECK(layers.Names[0] == "Default");
    CHECK(layers.SetName(2, "Hero"));
    CHECK(layers.SetName(63, "Far Layer"));
    CHECK_FALSE(layers.SetName(3, "Hero"));
    CHECK_FALSE(layers.SetName(3, " \t"));
    CHECK_FALSE(layers.SetName(3, "Bad##ID"));
    CHECK_FALSE(layers.SetName(64, "Invalid"));
    CHECK(layers.FindIndex("hero") == -1);
    project.PhysicsGravity2D = {1.5f, -3.25f};
    project.PhysicsGravity3D = {2, -4.5f, 6};
    layers.VisibleCount = 64;
    layers.SetCollision(2, 63, false);
    layers.SetCollision(63, 63, false);
    REQUIRE(project.Save());
    const FunkeProject loaded = FunkeProject::Load(root.string());
    CHECK(loaded.PhysicsLayers.Names == layers.Names);
    CHECK(loaded.PhysicsLayers.CollisionMasks == layers.CollisionMasks);
    CHECK(loaded.PhysicsLayers.VisibleCount == 64);
    CHECK((loaded.PhysicsGravity2D == project.PhysicsGravity2D));
    CHECK((loaded.PhysicsGravity3D == project.PhysicsGravity3D));
    CHECK_FALSE(loaded.PhysicsLayers.CanCollide(63, 2));
    CHECK_FALSE(loaded.PhysicsLayers.CanCollide(63, 63));
    CHECK(loaded.PhysicsLayers.CanCollide(0, 63));
    CHECK(loaded.PhysicsLayers.GetCollisionMask(0) == 0);
    CHECK((loaded.PhysicsLayers.GetCollisionMask(uint64_t{1} << 2) & (uint64_t{1} << 63)) == 0);
    CHECK((loaded.PhysicsLayers.GetCollisionMask((uint64_t{1} << 2) | 1) & (uint64_t{1} << 63)) != 0);

    REQUIRE(File::WriteAllText(project.ProjectFilePath, R"({"name":"Legacy","modules":["Funke.2D"]})"));
    const auto legacy = FunkeProject::Load(root.string());
    CHECK(legacy.PhysicsLayers.VisibleCount == 6);
    CHECK(legacy.PhysicsLayers.Names[0] == "Default");
    CHECK(legacy.PhysicsLayers.Names[1] == "UI");
    CHECK(legacy.PhysicsLayers.Names[2] == "Player");
    CHECK(legacy.PhysicsLayers.Names[3] == "Enemy");
    CHECK(legacy.PhysicsLayers.Names[4] == "World");
    CHECK(legacy.PhysicsLayers.Names[5] == "Pickup");
    CHECK((legacy.PhysicsGravity2D == Vec2(0, -9.8f)));
    CHECK((legacy.PhysicsGravity3D == Vec3(0, -9.81f, 0)));
    CHECK(legacy.PhysicsLayers.Names[15] == "Layer 15");
    CHECK(legacy.PhysicsLayers.GetCollisionMask(uint64_t{1} << 63) == UINT64_MAX);
}

TEST_CASE("Physics layers: compact defaults and saved layer configurations round-trip") {
    const auto root = std::filesystem::temp_directory_path() / ("FunkeLayerDefaults_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root / "Assets");
    struct Cleanup { std::filesystem::path Root; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(Root, ec); } } cleanup{root};
    FunkeProject project;
    project.Name = "Layer Defaults";
    project.RootDirectory = root.string();
    project.ProjectFilePath = (root / "project.json").string();
    auto& layers = project.PhysicsLayers;
    CHECK(layers.VisibleCount == 6);
    CHECK(layers.FindIndex("UI") == 1);
    CHECK(layers.FindIndex("Enemy") == 3);
    uint32_t expectedCount = 6;

    SUBCASE("six defaults stay compact after saving") {}
    SUBCASE("one visible layer is supported") { layers.VisibleCount = expectedCount = 1; }
    SUBCASE("an added layer stays visible") {
        layers.VisibleCount = expectedCount = 7;
        REQUIRE(layers.SetName(6, "Projectile"));
    }
    SUBCASE("existing 16-layer names and filtering are preserved") {
        layers.VisibleCount = expectedCount = 16;
        for (uint32_t i = 1; i < PhysicsLayerSettings::Count; ++i)
            REQUIRE(layers.SetName(i, "Layer " + std::to_string(i)));
        layers.SetCollision(1, 15, false);
    }
    SUBCASE("custom names can exchange default slots") {
        std::swap(layers.Names[1], layers.Names[3]);
    }
    SUBCASE("zero visible layers is repaired to one") { layers.VisibleCount = 0; expectedCount = 1; }
    SUBCASE("counts above capacity are clamped") { layers.VisibleCount = 100; expectedCount = 64; }

    REQUIRE(project.Save());
    const auto source = File::ReadAllText(project.ProjectFilePath);
    FunkeProject loaded;
    std::string error;
    REQUIRE_MESSAGE(FunkeProject::TryLoad(root.string(), loaded, &error, false), error);
    CHECK(loaded.PhysicsLayers.VisibleCount == expectedCount);
    CHECK(loaded.PhysicsLayers.Names == layers.Names);
    CHECK(loaded.PhysicsLayers.CollisionMasks == layers.CollisionMasks);
    CHECK(File::ReadAllText(project.ProjectFilePath) == source);
}

TEST_CASE("Physics layers: project.json only lists layers that differ from the defaults") {
    const auto root = std::filesystem::temp_directory_path() / ("FunkeLayerCompact_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root / "Assets");
    struct Cleanup { std::filesystem::path Root; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(Root, ec); } } cleanup{root};
    FunkeProject project;
    project.Name = "Compact Layers";
    project.RootDirectory = root.string();
    project.ProjectFilePath = (root / "project.json").string();
    const auto savedLayers = [&](Json::Value& saved) -> const Json::Value* {
        std::string error;
        REQUIRE_MESSAGE(Json::TryParse(File::ReadAllText(project.ProjectFilePath), saved, &error), error);
        return saved.FindMember("physicsLayers");
    };

    REQUIRE(project.Save());
    Json::Value saved;
    const Json::Value* layers = savedLayers(saved);
    REQUIRE(layers != nullptr);
    CHECK(layers->FindMember("names")->GetArray().size() == PhysicsLayerSettings::DefaultVisibleCount);
    CHECK(layers->FindMember("collisionMasks") == nullptr);
    FunkeProject loaded = FunkeProject::Load(root.string());
    CHECK(loaded.PhysicsLayers.Names == project.PhysicsLayers.Names);
    CHECK(loaded.PhysicsLayers.CollisionMasks == project.PhysicsLayers.CollisionMasks);

    REQUIRE(project.PhysicsLayers.SetName(9, "Projectile"));
    project.PhysicsLayers.SetCollision(9, 4, false);
    REQUIRE(project.Save());
    Json::Value changed;
    layers = savedLayers(changed);
    REQUIRE(layers != nullptr);
    CHECK(layers->FindMember("names")->GetArray().size() == 10);
    CHECK(layers->FindMember("collisionMasks")->GetArray().size() == 10);
    loaded = FunkeProject::Load(root.string());
    CHECK(loaded.PhysicsLayers.Names == project.PhysicsLayers.Names);
    CHECK(loaded.PhysicsLayers.CollisionMasks == project.PhysicsLayers.CollisionMasks);
    CHECK_FALSE(loaded.PhysicsLayers.CanCollide(4, 9));
    CHECK(loaded.PhysicsLayers.Names[10] == "Layer 10");

    // A project saved before the compact form, with all 64 rows, loads the same.
    std::string names = R"(["Default","UI","Player","Enemy","World","Pickup")";
    std::string masks = "[";
    for (uint32_t i = 6; i < PhysicsLayerSettings::Count; ++i) names += ",\"Layer " + std::to_string(i) + "\"";
    for (uint32_t i = 0; i < PhysicsLayerSettings::Count; ++i) masks += (i ? "," : "") + std::to_string(i == 3 ? ~(uint64_t{1} << 5) : i == 5 ? ~(uint64_t{1} << 3) : UINT64_MAX);
    REQUIRE(File::WriteAllText(project.ProjectFilePath, R"({"name":"Legacy","modules":["Funke.2D"],"physicsLayers":{"names":)"
        + names + R"(],"collisionMasks":)" + masks + R"(],"visibleCount":6}})"));
    const FunkeProject legacy = FunkeProject::Load(root.string());
    CHECK(legacy.PhysicsLayers.Names == PhysicsLayerSettings{}.Names);
    CHECK_FALSE(legacy.PhysicsLayers.CanCollide(3, 5));
    CHECK(legacy.PhysicsLayers.CanCollide(3, 4));
    CHECK(legacy.PhysicsLayers.CollisionMasks[63] == UINT64_MAX);
}

TEST_CASE("Physics layers: Default is reserved when loading and saving project settings") {
    const auto root = std::filesystem::temp_directory_path() / ("FunkeReservedLayer_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root / "Assets");
    struct Cleanup { std::filesystem::path Root; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(Root, ec); } } cleanup{root};
    const auto path = (root / "project.json").string();
    std::string names = R"(["Renamed", "Custom"])";
    std::string expectedSecondName = "Custom";
    SUBCASE("a renamed default is restored") {}
    SUBCASE("another slot cannot claim Default") {
        names = R"(["Renamed", "Default"])";
        expectedSecondName = "Layer 1";
    }
    SUBCASE("empty saved names still contain Default") {
        names = "[]";
        expectedSecondName = "Layer 1";
    }
    const auto source = R"({"projectFormatVersion":)" + std::to_string(FunkeProject::k_CurrentProjectFormatVersion)
        + R"(,"name":"Reserved Layer","engineVersion":"2026.1.0","modules":["Funke.2D"],"physicsLayers":{"visibleCount":0,"names":)"
        + names + R"(,"collisionMasks":[0]}})";
    REQUIRE(File::WriteAllText(path, source));
    FunkeProject loaded;
    std::string error;
    REQUIRE_MESSAGE(FunkeProject::TryLoad(root.string(), loaded, &error, false), error);
    CHECK(loaded.PhysicsLayers.Names[0] == "Default");
    CHECK(loaded.PhysicsLayers.FindIndex("Default") == 0);
    CHECK(loaded.PhysicsLayers.Names[1] == expectedSecondName);
    CHECK(loaded.PhysicsLayers.VisibleCount == 1);
    CHECK(loaded.PhysicsLayers.CollisionMasks[0] == 0);
    CHECK(File::ReadAllText(path) == source);

    loaded.PhysicsLayers.Names[0] = "Direct native edit";
    REQUIRE(loaded.Save());
    Json::Value saved;
    REQUIRE(Json::TryParse(File::ReadAllText(path), saved, &error));
    const auto* savedLayers = saved.FindMember("physicsLayers");
    REQUIRE(savedLayers != nullptr);
    const auto* savedNames = savedLayers->FindMember("names");
    REQUIRE(savedNames != nullptr);
    REQUIRE(savedNames->IsArray());
    // Only up to the last changed layer: slots 1..5 lost their built-in names here.
    REQUIRE(savedNames->GetArray().size() == PhysicsLayerSettings::DefaultVisibleCount);
    CHECK(savedNames->GetArray()[0].AsStringOr() == "Default");

    FunkeProject reloaded;
    REQUIRE_MESSAGE(FunkeProject::TryLoad(root.string(), reloaded, &error, false), error);
    CHECK(reloaded.PhysicsLayers.Names[0] == "Default");
    CHECK(reloaded.PhysicsLayers.Names[1] == expectedSecondName);
    CHECK(reloaded.PhysicsLayers.CollisionMasks == loaded.PhysicsLayers.CollisionMasks);
}

TEST_CASE("FunkeProject format 3 selects the script languages and older projects keep both") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("FunkeScriptingModules_" + std::to_string(suffix));
	fs::create_directories(root / "Assets" / "Scripts");
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{ root };
	const std::string projectFile = Path::ToUtf8(root / "project.json");
	const std::vector<std::string> both{ "Funke.2D", "Funke.Scripting.CSharp", "Funke.Scripting.Bolt" };
	// Formats before 4 also keep text shaping, which they always had.
	const std::vector<std::string> legacyAll{ "Funke.2D", "Funke.Scripting.CSharp", "Funke.Scripting.Bolt", "Funke.TextShaping" };
	std::string error;

	const std::string formatTwo = R"({"projectFormatVersion":2,"name":"Scripting","engineVersion":"2026.1.0","modules":["Funke.2D"]})";
	REQUIRE(File::WriteAllText(projectFile, formatTwo));
	FunkeProject legacy;
	REQUIRE_MESSAGE(FunkeProject::TryLoad(Path::ToUtf8(root), legacy, &error, false), error);
	CHECK(legacy.Modules == legacyAll);
	CHECK(File::ReadAllText(projectFile) == formatTwo);

	FunkeProject migrated;
	REQUIRE_MESSAGE(FunkeProject::TryLoad(Path::ToUtf8(root), migrated, &error), error);
	CHECK(migrated.ProjectFormatVersion == FunkeProject::k_CurrentProjectFormatVersion);
	CHECK(migrated.Modules == legacyAll);
	CHECK(File::ReadAllText(Path::ToUtf8(root / "project.json.pre-v2.bak")) == formatTwo);
	Json::Value saved;
	REQUIRE(Json::TryParse(File::ReadAllText(projectFile), saved));
	CHECK(saved.FindMember("projectFormatVersion")->AsIntOr(-1) == FunkeProject::k_CurrentProjectFormatVersion);
	REQUIRE(saved.FindMember("modules"));
	CHECK(saved.FindMember("modules")->GetArray().size() == 4);

	REQUIRE(File::WriteAllText(projectFile,
		R"({"projectFormatVersion":3,"name":"Scripting","engineVersion":"2026.1.0","modules":["Funke.2D","Funke.Scripting.Bolt"]})"));
	FunkeProject boltOnly;
	REQUIRE_MESSAGE(FunkeProject::TryLoad(Path::ToUtf8(root), boltOnly, &error, false), error);
	CHECK(boltOnly.Modules == std::vector<std::string>{ "Funke.2D", "Funke.Scripting.Bolt", "Funke.TextShaping" });
	CHECK_FALSE(boltOnly.HasModule(EngineModules::k_IdCSharp));
	CHECK(boltOnly.HasModule(EngineModules::k_IdBolt));

	// From format 4 on, text shaping is only on when the project lists it.
	REQUIRE(File::WriteAllText(projectFile,
		R"({"projectFormatVersion":4,"name":"Scripting","engineVersion":"2026.1.0","modules":["Funke.2D","Funke.Scripting.Bolt"]})"));
	FunkeProject current;
	REQUIRE_MESSAGE(FunkeProject::TryLoad(Path::ToUtf8(root), current, &error, false), error);
	CHECK_FALSE(current.HasModule(EngineModules::k_IdTextShaping));
	REQUIRE(File::WriteAllText(projectFile,
		R"({"projectFormatVersion":3,"name":"Scripting","engineVersion":"2026.1.0","modules":["Funke.2D","Funke.Scripting.Bolt"]})"));

	CHECK_FALSE(boltOnly.HasScriptSources(".cs"));
	CHECK(boltOnly.FindDisabledLanguageScripts().empty());
	REQUIRE(File::WriteAllText(Path::ToUtf8(root / "Assets" / "Scripts" / "Player.cs"), "class Player {}"));
	REQUIRE(File::WriteAllText(Path::ToUtf8(root / "Assets" / "Scripts" / "Mover.BOLT"), "import Funke"));
	REQUIRE(File::WriteAllText(Path::ToUtf8(root / "Assets" / "Notes.txt"), "not a script"));
	CHECK(boltOnly.HasScriptSources(".cs"));
	CHECK(boltOnly.HasScriptSources(".bolt"));
	CHECK(boltOnly.FindDisabledLanguageScripts() == std::vector<std::string>{ "Assets/Scripts/Player.cs" });
	boltOnly.Modules = { "Funke.2D" };
	CHECK(boltOnly.FindDisabledLanguageScripts()
		== std::vector<std::string>{ "Assets/Scripts/Mover.BOLT", "Assets/Scripts/Player.cs" });
	CHECK(boltOnly.FindDisabledLanguageScripts(1).size() == 1);
	boltOnly.Modules = both;
	CHECK(boltOnly.FindDisabledLanguageScripts().empty());
}

TEST_CASE("Moving and removing physics layers keeps names, collision pairs and masks together") {
	PhysicsLayerSettings layers;
	layers.VisibleCount = 6; // Default, UI, Player, Enemy, World, Pickup
	layers.SetCollision(2, 3, false); // Player / Enemy

	PhysicsLayerSettings::IndexMap map{};
	CHECK_FALSE(layers.Move(0, 2, map));
	CHECK_FALSE(layers.Move(2, 6, map));
	REQUIRE(layers.Move(2, 4, map)); // Player to the slot of World
	CHECK(layers.Names[2] == "Enemy");
	CHECK(layers.Names[3] == "World");
	CHECK(layers.Names[4] == "Player");
	CHECK_FALSE(layers.CanCollide(4, 2));
	CHECK_FALSE(layers.CanCollide(2, 4));
	CHECK(layers.CanCollide(3, 4));
	// A mask of Player | Enemy still means Player | Enemy.
	CHECK(PhysicsLayerSettings::RemapMask((1ull << 2) | (1ull << 3), map) == ((1ull << 4) | (1ull << 2)));

	CHECK_FALSE(layers.Remove(0, map));
	REQUIRE(layers.Remove(2, map)); // Enemy
	CHECK(layers.VisibleCount == 5);
	CHECK(layers.Names[2] == "World");
	CHECK(layers.Names[3] == "Player");
	CHECK(layers.FindIndex("Enemy") == -1);
	// Unused slots keep their own generated names, so project.json stays short.
	CHECK(layers.Names[7] == "Layer 7");
	CHECK(layers.Names[PhysicsLayerSettings::Count - 1] == "Layer 63");
	CHECK(PhysicsLayerSettings::RemapMask((1ull << 2) | (1ull << 4), map) == (1ull << 3));
	// The freed last slot is a fresh layer that collides with everything.
	CHECK_FALSE(layers.Names[PhysicsLayerSettings::Count - 1].empty());
	for (uint32_t other = 0; other < PhysicsLayerSettings::Count; ++other)
		CHECK(layers.CanCollide(PhysicsLayerSettings::Count - 1, other));
	CHECK(layers.CanCollide(3, 2));
}

TEST_CASE("The default splash logo is drawn dark on a light background and white on a dark one") {
	float tint[3] = {};
	SplashAssetResolve::DefaultLogoTint(0.945f, 0.96f, 0.976f, tint);
	CHECK(tint[0] < 0.3f);
	SplashAssetResolve::DefaultLogoTint(1.0f, 1.0f, 1.0f, tint);
	CHECK(tint[1] < 0.3f);
	SplashAssetResolve::DefaultLogoTint(0.05f, 0.05f, 0.07f, tint);
	CHECK(tint[0] == 1.0f);
	CHECK(tint[2] == 1.0f);
	// Saturated blue (Kompass style) stays white: white contrasts more than the dark tint.
	SplashAssetResolve::DefaultLogoTint(0.15f, 0.4f, 0.92f, tint);
	CHECK(tint[0] == 1.0f);
}
