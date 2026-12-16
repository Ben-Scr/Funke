#include <doctest/doctest.h>
#include "../../../Funke-CLI/src/Commands/SceneSchema.hpp"

#include "Core/Application.hpp"
#include "Core/PackageHost.hpp"
#include "Packages/StaticPackages.hpp"
#include "Scene/SceneManager.hpp"
#include "Utils/Process.hpp"

#include <string>

// `funke schema --project` and `funke validate` load the project's packages so their components get exact key sets.
// The reference package in Tests/Fixtures/TransactionReferencePackage stands in for one, loaded as a static package.
extern "C" int FunkePackage_OnLoad();
extern "C" void FunkePackage_OnUnload();

using namespace Funke;

namespace {
	struct PackageHostFixture {
		struct HostApplication : Application {
			ApplicationConfig GetConfiguration() const override {
				auto config = ApplicationConfig::Headless();
				config.EnablePhysics2D = config.EnableAudio = config.EnableScripting = config.EnablePackageHost = false;
				config.JobSystemWorkerCount = 1;
				return config;
			}
			void ConfigureScenes() override {
				SceneManager::RegisterScene("Package schema host").WithoutDefaultCamera2D().SetAsStartupScene();
			}
		} App;

		PackageHostFixture() {
			StaticPackages::Register({ "Funke.TransactionReference", "1.0.0", nullptr, &FunkePackage_OnLoad, &FunkePackage_OnUnload });
			REQUIRE(App.BeginRun());
			PackageHost::LoadAll();
			REQUIRE(PackageHost::IsPackageLoaded("Funke.TransactionReference"));
		}
		~PackageHostFixture() {
			PackageHost::UnloadAll();
			Application::SetIsPlaying(false);
			App.FinishRunCycle();
			Process::ResetCancellation();
		}
	};

	const Json::Value* EntityComponent(const Json::Value& schema, const char* component) {
		const Json::Value* defs = schema.FindMember("$defs");
		const Json::Value* entity = defs ? defs->FindMember("entity") : nullptr;
		const Json::Value* properties = entity ? entity->FindMember("properties") : nullptr;
		return properties ? properties->FindMember(component) : nullptr;
	}
}

TEST_CASE("Scene schema without loaded packages leaves package components open") {
	const Json::Value schema = Cli::SceneSchema::Build("scene");
	CHECK_FALSE(EntityComponent(schema, "ReferenceBeacon"));
	CHECK(EntityComponent(schema, "SpriteRenderer"));
	const Json::Value* description = schema.FindMember("description");
	REQUIRE(description);
	CHECK(description->AsStringOr().find("--project") != std::string::npos);
}

TEST_CASE("Scene schema lists a loaded package's components with the keys their reader looks up") {
	PackageHostFixture fixture;
	for (const char* kind : { "scene", "prefab" }) {
		CAPTURE(kind);
		const Json::Value schema = Cli::SceneSchema::Build(kind);
		const Json::Value* beacon = EntityComponent(schema, "ReferenceBeacon");
		REQUIRE(beacon);
		const Json::Value* closed = beacon->FindMember("additionalProperties");
		REQUIRE(closed);
		CHECK(closed->IsBool());
		CHECK_FALSE(closed->AsBoolOr(true));
		const Json::Value* properties = beacon->FindMember("properties");
		REQUIRE(properties);
		CHECK(properties->FindMember("strength"));
		CHECK(properties->FindMember("channel"));
		CHECK(properties->GetObject().size() == 2);
		const Json::Value* componentDescription = beacon->FindMember("description");
		REQUIRE(componentDescription);
		CHECK(componentDescription->AsStringOr().find("from package Funke.TransactionReference") != std::string::npos);
		const Json::Value* description = schema.FindMember("description");
		REQUIRE(description);
		CHECK(description->AsStringOr().find("loaded packages Funke.TransactionReference") != std::string::npos);
		// Built-ins keep their schema while a package is loaded.
		CHECK(EntityComponent(schema, "SpriteRenderer"));
	}
}
