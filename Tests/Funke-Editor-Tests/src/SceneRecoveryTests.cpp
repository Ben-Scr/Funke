#include <doctest/doctest.h>

#include "Core/Application.hpp"
#include "Editor/SceneRecovery.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneDefinition.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/StagedFile.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

using namespace Funke;

namespace {
	class RecoveryTestApplication final : public Application {
	public:
		explicit RecoveryTestApplication(std::filesystem::path root) : m_Root(std::move(root)) {}

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Headless();
			config.EnablePhysics2D = false;
			config.EnableAudio = false;
			config.EnableScripting = false;
			config.EnablePackageHost = false;
			config.JobSystemWorkerCount = 1;
			return config;
		}

		void ConfigureScenes() override {
			SceneManager::RegisterScene("Recovery")
				.OnLoad([](Scene& scene) { scene.CreateEntity("Original"); })
				.WithoutDefaultCamera2D()
				.SetAsStartupScene();
		}

		void Start() override {
			SetIsPlaying(false);
			Scene* scene = SceneManager::GetActiveScene();
			REQUIRE(scene);
			scene->MarkDirty();
			SceneRecovery::SnapshotResult result = SceneRecovery::SnapshotDirtyScenes();
			const auto directory = m_Root / ".funke" / "Recovery";
			const auto snapshot = directory / "Recovery.scene";
			REQUIRE(std::filesystem::is_regular_file(snapshot));
			CHECK(result.Saved == std::vector<std::string>{ "Recovery" });
			CHECK_FALSE(result.HasFailures());
			CHECK(result.OlderCopies.empty());
			CHECK(SceneRecovery::DescribeCrashSnapshot(result).find("were kept") != std::string::npos);
			const auto original = File::ReadAllBytes(snapshot.string());
			REQUIRE_FALSE(original.empty());
			CHECK(scene->IsDirty());

			// A second editor must never snapshot the UI overlay or prune the first editor's copies.
			const auto ui = SceneRecovery::Store::UIEditor;
			CHECK(SceneRecovery::SnapshotDirtyScenes(ui).Saved.empty());
			CHECK(SceneRecovery::SnapshotDirtyScenes(ui, scene).Saved == result.Saved);
			const auto uiCopy = SceneRecovery::RecoveryDirectory(ui) / "Recovery.scene";
			REQUIRE(std::filesystem::is_regular_file(uiCopy));
			const auto newer = SceneRecovery::SnapshotDirtyScenes(ui, scene, 42);
			REQUIRE(newer.EditedCopy != uiCopy);
			CHECK(std::filesystem::is_regular_file(newer.EditedCopy));
			CHECK(std::filesystem::is_regular_file(uiCopy));
			const auto target = m_Root / "restored.scene";
			REQUIRE(File::WriteAllText(target.string(), "existing scene"));
			const std::vector<SceneRecovery::PendingScene> pending{ { "Recovery", uiCopy, target.string() } };
			std::string restoreError;
			REQUIRE(File::WriteAllText(uiCopy.string(), "bad data"));
			CHECK_FALSE(SceneRecovery::RestoreAll(pending, &restoreError));
			CHECK_FALSE(restoreError.empty());
			CHECK(File::ReadAllText(target.string()) == "existing scene");
			CHECK_FALSE(std::filesystem::exists(target.string() + ".bak"));
			for (const auto* invalid : { R"({"name":"Recovery","entities":[null]})",
				R"({"name":"Recovery","entities":[{"uuid":"101"},{"uuid":"101"}]})" }) {
				REQUIRE(File::WriteAllText(uiCopy.string(), invalid));
				CHECK_FALSE(SceneRecovery::RestoreAll(pending, &restoreError));
				CHECK(File::ReadAllText(uiCopy.string()) == invalid);
				CHECK(File::ReadAllText(target.string()) == "existing scene");
				CHECK_FALSE(std::filesystem::exists(target.string() + ".bak"));
			}
			REQUIRE(File::WriteAllBytes(uiCopy.string(), original));
			FileTesting::FailNextClose();
			CHECK_FALSE(SceneRecovery::RestoreAll(pending, &restoreError));
			CHECK(File::ReadAllText(target.string()) == "existing scene");
			CHECK(std::filesystem::exists(uiCopy));
			REQUIRE(SceneRecovery::RestoreAll(pending));
			CHECK(File::ReadAllText(target.string() + ".bak") == "existing scene");
			CHECK_FALSE(std::filesystem::exists(uiCopy));
			CHECK(std::filesystem::exists(newer.EditedCopy));
			CHECK(File::ReadAllBytes(target.string()) == original);
			CHECK(std::filesystem::exists(snapshot));

			// A failed write keeps the previous copy and says so instead of claiming success.
			scene->CreateEntity("Unsaved edit");
			scene->MarkDirty();
			FileTesting::FailNextClose();
			result = SceneRecovery::SnapshotDirtyScenes();
			CHECK(std::filesystem::is_regular_file(snapshot));
			CHECK(File::ReadAllBytes(snapshot.string()) == original);
			CHECK(scene->IsDirty());
			CHECK(result.Saved.empty());
			CHECK(result.Failed == std::vector<std::string>{ "Recovery" });
			CHECK(result.OlderCopies == std::vector<std::string>{ "Recovery" });
			std::string text = SceneRecovery::DescribeCrashSnapshot(result);
			CHECK(text.find("were kept") == std::string::npos);
			CHECK(text.find("earlier copy will be offered") != std::string::npos);

			std::error_code error;
			result = SceneRecovery::SnapshotDirtyScenes();
			CHECK(File::ReadAllBytes(snapshot.string()) != original);
			CHECK(scene->IsDirty());
			CHECK(result.Saved == std::vector<std::string>{ "Recovery" });

			// Play mode writes nothing and reports the copy that is still there.
			SetIsPlaying(true);
			result = SceneRecovery::SnapshotDirtyScenes();
			SetIsPlaying(false);
			CHECK_FALSE(result.SkipReason.empty());
			CHECK(result.Saved.empty());
			CHECK(result.OlderCopies == std::vector<std::string>{ "Recovery" });
			text = SceneRecovery::DescribeCrashSnapshot(result);
			CHECK(text.find("Play mode") != std::string::npos);
			CHECK(text.find("earlier recovery copy") != std::string::npos);

			scene->ClearDirty();
			result = SceneRecovery::SnapshotDirtyScenes();
			CHECK_FALSE(std::filesystem::exists(snapshot));
			CHECK(SceneRecovery::DescribeCrashSnapshot(result) == "There were no unsaved scene changes.");

			// No folder can be created and no earlier copy exists: the changes are reported lost.
			std::filesystem::remove_all(directory, error);
			{ std::ofstream blocker(directory); blocker << "not a folder"; }
			scene->MarkDirty();
			result = SceneRecovery::SnapshotDirtyScenes();
			CHECK(scene->IsDirty());
			CHECK(result.Failed == std::vector<std::string>{ "Recovery" });
			CHECK(result.OlderCopies.empty());
			CHECK(result.Error.find("Could not create") != std::string::npos);
			text = SceneRecovery::DescribeCrashSnapshot(result);
			CHECK(text.find("unsaved changes are lost") != std::string::npos);
			CHECK(text.find("were kept") == std::string::npos);
			std::filesystem::remove(directory, error);
			scene->ClearDirty();
			Completed = true;
			Quit();
		}

		bool Completed = false;

	private:
		std::filesystem::path m_Root;
	};
}

TEST_CASE("Recovery crash text names saved, older and lost scenes separately") {
	SceneRecovery::SnapshotResult result;
	result.Saved = { "A" };
	result.Failed = { "B", "C" };
	result.Error = "disk full";
	result.OlderCopies = { "B", "D" };
	const std::string text = SceneRecovery::DescribeCrashSnapshot(result);
	CHECK(text.find("Unsaved changes in 'A' were kept") != std::string::npos);
	CHECK(text.find("No recovery copy could be written for 'B' (disk full). An earlier copy") != std::string::npos);
	CHECK(text.find("No recovery copy could be written for 'C' (disk full). Their unsaved changes are lost.") != std::string::npos);
	CHECK(text.find("An earlier recovery copy of 'D' will be offered") != std::string::npos);
}

TEST_CASE("Recovery preserves the last successful snapshot after a write failure") {
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const auto root = std::filesystem::temp_directory_path() / ("FunkeRecoveryTest_" + std::to_string(suffix));
	struct Cleanup {
		std::filesystem::path Root;
		~Cleanup() {
			ProjectManager::SetCurrentProject(nullptr);
			std::error_code error;
			std::filesystem::remove_all(Root, error);
		}
	} cleanup{ root };
	std::filesystem::create_directories(root / "Assets");
	auto project = std::make_unique<FunkeProject>();
	project->Name = "Recovery Test";
	project->RootDirectory = root.string();
	project->AssetsDirectory = (root / "Assets").string();
	ProjectManager::SetCurrentProject(std::move(project));
	RecoveryTestApplication app(root);
	CHECK(app.Run() == 0);
	CHECK(app.Completed);
}
