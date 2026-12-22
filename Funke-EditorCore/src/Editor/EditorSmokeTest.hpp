#pragma once

#include "Core/Log.hpp"
#include "Core/UUID.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/SceneSerializerStorage.hpp"

#include <filesystem>
#include <memory>
#include <stdexcept>

namespace Funke::EditorSmokeTest {
	// Runs the scene and project save paths into a scratch directory: the smoke test may run on a
	// user's project, and re-saving there would turn hand-written JSON scenes binary and drop unknown keys.
	inline void VerifyCiSmokeSaveRoundTrip(const FunkeProject& project, Scene& scene) {
		std::error_code ec;
		const std::filesystem::path scratchDir = std::filesystem::temp_directory_path(ec)
			/ ("Funke-CiSmoke-" + std::to_string(static_cast<uint64_t>(Funke::UUID())));
		if (ec || !std::filesystem::create_directory(scratchDir, ec)) {
			throw std::runtime_error("Editor CI smoke test could not create its scratch directory: " + ec.message());
		}
		struct ScratchCleanup {
			std::filesystem::path Dir;
			~ScratchCleanup() { std::error_code ignored; std::filesystem::remove_all(Dir, ignored); }
		} cleanup{ scratchDir };

		const SceneSerializationFormat format =
			project.AssetSerializationFormat == FunkeProject::ProjectAssetSerializationFormat::Binary
				? SceneSerializationFormat::Binary
				: SceneSerializationFormat::Json;
		const std::string scenePath = Path::ToUtf8(scratchDir / "SmokeTest.scene");
		if (!SceneSerializerStorage::WriteRootToFile(scenePath, SceneSerializer::SerializeScene(scene), format)) {
			throw std::runtime_error("Editor CI smoke test could not save the active scene");
		}
		Json::Value sceneRoot;
		std::string error;
		const std::unique_ptr<Scene> reloadedScene = Scene::CreateDetachedScene(scene.GetName());
		if (!SceneSerializerStorage::ReadRootFromFile(scenePath, sceneRoot, &error)
			|| !SceneSerializer::DeserializeScene(*reloadedScene, sceneRoot, "editor CI smoke test")) {
			throw std::runtime_error("Editor CI smoke test could not reload the saved scene: " + error);
		}

		FunkeProject projectCopy = project;
		// TryLoad converts legacy fields in memory even when on-disk migration is disabled.
		// Only the new scratch file should be written in the current format.
		projectCopy.ProjectFormatVersion = FunkeProject::k_CurrentProjectFormatVersion;
		projectCopy.ProjectFilePath = Path::ToUtf8(scratchDir / "project.json");
		projectCopy.LastOpenedScene = scene.GetName();
		// Save() also refreshes the csproj's FunkeDefines.props; that stays the real project's business.
		projectCopy.CsprojPath.clear();
		Json::Value projectRoot;
		if (!projectCopy.Save()
			|| !Json::TryParse(File::ReadAllText(projectCopy.ProjectFilePath), projectRoot, &error)
			|| !projectRoot.IsObject()) {
			throw std::runtime_error("Editor CI smoke test could not save project metadata: " + error);
		}
	}

	inline void Verify(Scene* active) {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) {
			throw std::runtime_error("Editor CI smoke test has no valid project");
		}
		if (!active || !active->IsLoaded()) {
			throw std::runtime_error("Editor CI smoke test has no loaded active scene");
		}
		VerifyCiSmokeSaveRoundTrip(*project, *active);

		FNK_INFO_TAG("Editor", "Editor CI smoke test opened project: {}; scene: {}",
			project->Name, active->GetName());
	}
}
